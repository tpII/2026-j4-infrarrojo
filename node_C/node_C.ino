/**
 * node_C.ino — Nodo 0x3 (ESP32 Wemos D1 R32)
 *
 * Nodo genérico de la red IREthernet con soporte de:
 *   - CSMA/CA sobre infrarrojo
 *   - Stop-and-Wait ARQ con Deduplicación por número de secuencia
 *   - Fragmentación y reensamblado de mensajes largos (strings)
 *   - Visualización HEX y ASCII formateado
 *   - Alimentación simulada directa en pines consecutivos
 *   - Registro en vivo por WiFi (AP "IREthernet-C", http://192.168.4.1)
 *   - Observador del canal: informa todas las tramas que escucha (también las que no
 *     son para C y los ACK ajenos), retransmisiones, ACK perdidos, tramas rotas,
 *     señales sueltas, tiempos y ocupación del canal (líneas [OBS], [CHAN], [LINK])
 *   - Arranque coordinado: P arma una prueba, G emite el GO (igual que en A y B)
 *
 * Comandos: los mismos de node_A (ver ahí), más O / O 0 / O 1 para el observador.
 * El formato de todo lo que se imprime está en docs/interfaz_serie.md.
 *
 * Tareas (FreeRTOS):
 *   Core 1: loop() de Arduino = tarea IR (recepción, send() bloqueante, comandos).
 *   Core 0: WiFi, servidor HTTP (puerto 80) y WebSocket (puerto 81).
 *   Todo lo que se imprime por Serial (aplicación y librería) se copia a un ring
 *   buffer de líneas; la tarea web lo vacía hacia los navegadores. La tarea IR nunca
 *   espera a la red: si la web se atrasa, se pisan las líneas más viejas.
 *
 * Conexión física sin jumpers (módulos con patas GND - VCC - OUT/DAT):
 *   Bloque EMISOR (IO26, IO25, IO17):
 *     IO26 -> GND
 *     IO25 -> VCC (OUTPUT HIGH)
 *     IO17 -> DAT (Señal TX)
 *
 *   Bloque RECEPTOR (IO16, IO27, IO14):
 *     IO16 -> OUT (Señal RX)
 *     IO27 -> VCC (OUTPUT HIGH)
 *     IO14 -> GND (OUTPUT LOW)
 *
 * Proyecto: TdP2 2026 — IREthernet
 */

#include <IREthernet.h>

// ============================================================
// WiFi (terminal web)
// ============================================================
#define WIFI_ENABLED  1               ///< 0 = compilar sin WiFi (escenario E12)
#define WIFI_SSID     "IREthernet-C"
#define WIFI_PASS     "irethernet"    ///< WPA2: mínimo 8 caracteres
#define WIFI_CHANNEL  1
#define WIFI_MAX_STA  4               ///< navegadores conectados a la vez
/**
 * Potencia de TX del WiFi. Con la máxima (~20 dBm) el pico de corriente al encender la
 * radio dispara el brownout de la placa alimentada por USB; 8,5 dBm alcanza para un
 * celular a pocos metros y además emite menos cerca del receptor IR.
 */
#define WIFI_TX_POWER WIFI_POWER_8_5dBm

#if WIFI_ENABLED
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#endif

// ============================================================
// Pines — ESP32 Wemos D1 R32
// ============================================================
#define TX_GND_PIN    26   // GND módulo TX
#define TX_VCC_PIN    25   // VCC módulo TX (HIGH)
#define IR_SEND_PIN   17   // DAT (Señal TX RMT)

#define IR_RECV_PIN   16   // OUT (Señal RX RMT al girar módulo)
#define RX_VCC_PIN    27   // VCC módulo RX (HIGH)
#define RX_GND_PIN    14   // GND módulo RX (LOW)

#define SETUP_SIMULATED_POWER() \
    do { \
        pinMode(TX_GND_PIN, OUTPUT); digitalWrite(TX_GND_PIN, LOW);  \
        pinMode(TX_VCC_PIN, OUTPUT); digitalWrite(TX_VCC_PIN, HIGH); \
        pinMode(RX_GND_PIN, OUTPUT); digitalWrite(RX_GND_PIN, LOW);  \
        pinMode(RX_VCC_PIN, OUTPUT); digitalWrite(RX_VCC_PIN, HIGH); \
    } while(0)

// ============================================================
// Dirección de este nodo en la red
// ============================================================
#define MY_ADDR  0x3

// ============================================================
// Tipos de mensaje de la capa de aplicación
// ============================================================
#define APP_PING       0x01  ///< "estoy vivo"
#define APP_PONG       0x02  ///< respuesta a PING
#define APP_DATA       0x03  ///< datos genéricos (payload[1] = contador)
#define APP_FRAG_CONT  0x40  ///< fragmento de string (continúa)
#define APP_FRAG_END   0x41  ///< último fragmento de string (fin)
#define APP_GO         0x52  ///< arranque coordinado (broadcast): payload[1] = segundos hasta el inicio

// El inicio tiene que caer después de la última copia del GO (~2,1 s después de la primera)
#define GO_MIN_S       3
#define GO_MAX_S       60

// Fragmentos: payload[0] = CONT/END, payload[1] = (MSG_ID << 4) | FRAG_IDX,
// payload[2..7] = hasta 6 bytes de texto. FRAG_IDX de 4 bits → máx 16 fragmentos.
#define APP_FRAG_HDR       2
#define APP_FRAG_TEXT_MAX  (IRETH_MAX_PAYLOAD - APP_FRAG_HDR)
#define APP_MAX_FRAGS      16
#define MAX_MSG_LEN        (APP_FRAG_TEXT_MAX * APP_MAX_FRAGS)  ///< 96 bytes

// ============================================================
// Estado de aplicación
// ============================================================
static uint8_t txCounter = 0;          ///< contador de transmisiones simples
static uint8_t txMsgId   = 0;          ///< ID del próximo mensaje fragmentado (cicla 0–15)
static String  customMessage = "";     ///< string custom a enviar si está seteado

// Reensamblado en recepción: un buffer por nodo origen, para que los fragmentos
// de mensajes distintos nunca se mezclen. Un mensaje a medias se descarta si
// llega un fragmento fuera de secuencia, el inicio de otro mensaje o vence el timeout.
#define REASM_SLOTS       2        ///< en una red de 3 nodos hay como mucho 2 orígenes
#define REASM_TIMEOUT_MS  30000UL  ///< > peor caso entre fragmentos (5 reintentos sin ACK)

struct ReasmSlot {
    bool          active;
    uint8_t       src;
    uint8_t       msgId;
    uint8_t       nextFrag;     ///< índice del próximo fragmento esperado
    uint8_t       len;
    unsigned long lastMs;       ///< momento del último fragmento aceptado
    char          buf[MAX_MSG_LEN + 1];
};
static ReasmSlot reasm[REASM_SLOTS];

// Contadores de aplicación para las pruebas (se ponen en cero con 'R')
static uint16_t appMsgsOk      = 0;  ///< mensajes fragmentados reensamblados completos
static uint16_t appMsgsDropped = 0;  ///< mensajes incompletos descartados
static uint16_t appDataRx      = 0;  ///< mensajes simples (contador) recibidos

// Corrida armada con 'P': arranca cuando llega (o se emite) un GO
static bool          runArmed   = false;
static uint8_t       runDst     = 0;
static uint16_t      runN       = 0;
static bool          runPending = false;  ///< GO recibido: inicio programado en runStartMs
static unsigned long runStartMs = 0;
static unsigned long goRefMs    = 0;      ///< referencia común de tiempo del último GO

// Buffer de lectura por Serial
static String   serialLineBuf = "";

// Arduino inserta los prototipos antes de la primera función: el tipo tiene que existir
struct ObsLink;

// ============================================================
// Registro: Serial + ring buffer de líneas
// ============================================================
#define LOG_LINES     200
#define LOG_LINE_MAX  160   ///< las líneas más largas se parten en varias

struct LogLine {
    uint32_t ms;                ///< millis() al empezar la línea
    char     text[LOG_LINE_MAX];
};
static LogLine      logRing[LOG_LINES];
static uint32_t     logCount = 0;    ///< total de líneas escritas (índice absoluto)
static portMUX_TYPE logMux   = portMUX_INITIALIZER_UNLOCKED;

/** Agrega una línea completa al ring buffer. No bloquea: pisa la más vieja. */
void logPush(uint32_t ms, const char* text, size_t len) {
    if (len > LOG_LINE_MAX - 1) len = LOG_LINE_MAX - 1;
    portENTER_CRITICAL(&logMux);
    LogLine& l = logRing[logCount % LOG_LINES];
    l.ms = ms;
    memcpy(l.text, text, len);
    l.text[len] = '\0';
    logCount++;
    portEXIT_CRITICAL(&logMux);
}

/** Copia la línea n del ring buffer. false si ya fue pisada o todavía no existe. */
bool logGet(uint32_t n, LogLine& out) {
    bool ok;
    portENTER_CRITICAL(&logMux);
    ok = n < logCount && logCount - n <= LOG_LINES;
    if (ok) out = logRing[n % LOG_LINES];
    portEXIT_CRITICAL(&logMux);
    return ok;
}

uint32_t logTotal() {
    portENTER_CRITICAL(&logMux);
    uint32_t n = logCount;
    portEXIT_CRITICAL(&logMux);
    return n;
}

/**
 * Reemplazo de Serial: escribe en el UART como siempre y además arma las líneas del
 * registro. Solo la usa la tarea IR (aplicación y librería); la lectura va directo al UART.
 */
class LogTee : public Stream {
public:
    void   begin(unsigned long baud) {
        // Sin buffer de TX, cada print espera a que el UART saque los bytes (~10 ms por
        // línea de [OBS]) y frena la tarea IR. Tiene que configurarse antes de begin().
        Serial0.setTxBufferSize(2048);
        Serial0.begin(baud);
    }
    size_t write(uint8_t c) override { Serial0.write(c); addChar(c); return 1; }
    size_t write(const uint8_t* buf, size_t n) override {
        Serial0.write(buf, n);
        for (size_t i = 0; i < n; i++) addChar(buf[i]);
        return n;
    }
    int  available() override { return Serial0.available(); }
    int  read()      override { return Serial0.read(); }
    int  peek()      override { return Serial0.peek(); }
    void flush()     override { Serial0.flush(); }
    /** La tarea IR dejó una línea a medio escribir (la tarea web no debe cortarla). */
    bool midLine() const { return _len != 0; }

private:
    char              _line[LOG_LINE_MAX];
    volatile uint16_t _len = 0;  ///< lo lee la tarea web (midLine) desde el otro core
    uint32_t          _ms  = 0;

    void addChar(uint8_t c) {
        if (c == '\r') return;
        if (c == '\n') { commit(); return; }
        // Línea demasiado larga: se parte antes de un carácter nuevo (nunca a la mitad de
        // un carácter UTF-8), dejando lugar para sus bytes de continuación.
        if ((c & 0xC0) != 0x80 && _len >= LOG_LINE_MAX - 5) commit();
        if (_len == 0) _ms = millis();
        if (_len < LOG_LINE_MAX - 1) _line[_len++] = (char)c;
    }
    void commit() {
        if (_len == 0) _ms = millis();
        logPush(_ms, _line, _len);
        _len = 0;
    }
};
static LogTee Log;

// A partir de acá, todo Serial.* del sketch pasa por el registro
#undef Serial
#define Serial Log

// ============================================================
// Observador del canal
// ============================================================
// La librería avisa cada evento del canal: tramas de cualquier origen y destino (también
// los ACK ajenos), tramas propias, tramas rotas y señales IR sueltas. El aviso llega desde
// adentro de la librería, incluso en medio de un send(), así que solo se encola; el
// análisis y la impresión se hacen desde el loop (obsDrain). C solo ve lo que llega a su
// receptor, y mientras transmite está sorda. Formato de las líneas: docs/interfaz_serie.md.

#define OBS_QUEUE_LEN    32
#define OBS_LINKS        12        ///< pares origen→destino distintos que se siguen
#define OBS_SUMMARY_MS   30000UL   ///< resumen automático cada 30 s si hubo actividad
#define OBS_LINE_MAX     160

static IRObsEvent obsQueue[OBS_QUEUE_LEN];
static uint8_t    obsHead  = 0;
static uint8_t    obsCount = 0;
static uint16_t   obsLost  = 0;     ///< eventos descartados por cola llena (sin informar aún)
static bool       obsLines = true;  ///< imprimir una línea [OBS] por evento

/** Estado y contadores de un enlace origen→destino (unicast o broadcast) */
struct ObsLink {
    uint8_t       src, dst;
    bool          open;       ///< se vio un DATA de este enlace (el último)
    bool          acked;      ///< ...y ya se vio su ACK
    uint8_t       seq;        ///< SEQ de ese DATA
    unsigned long dataEndMs;  ///< fin de ese DATA
    uint16_t      data;       ///< DATA nuevos (o broadcasts distintos)
    uint16_t      retx;       ///< retransmisiones: el mismo SEQ otra vez
    uint16_t      copies;     ///< copias repetidas de broadcast
    uint16_t      acks;       ///< ACK vistos
    uint16_t      ackLost;    ///< retransmisiones de un DATA cuyo ACK C sí vio (no llegó al emisor)
    uint16_t      noAck;      ///< DATA que quedaron sin ACK visible
    uint32_t      bytes;      ///< payload de los DATA nuevos
    uint32_t      ackLatSum;  ///< suma de latencias fin del DATA → fin del ACK
};
static ObsLink obsLinks[OBS_LINKS];
static uint8_t obsLinkCount = 0;

static struct {
    unsigned long sinceMs;        ///< inicio de la ventana (último R)
    uint32_t      busyMs;         ///< tiempo con el canal ocupado (tramas, rotas, sueltas)
    uint32_t      ownMs;          ///< parte de busyMs que transmitió C (está sorda)
    uint16_t      rx, tx, stray;
    uint16_t      err[8];         ///< tramas rotas por motivo (IRETH_ERR_*)
    uint32_t      lost;           ///< eventos perdidos por cola llena
    unsigned long lastActMs;
    unsigned long lastSummaryMs;
} obsChan;

/**
 * Motivo propio del sketch para obsChan.err[] (la librería usa 1-7): ráfaga de señales
 * sueltas que en realidad es una trama sin preamble. Pasa cuando dos nodos transmiten a la
 * vez: los preambles superpuestos no se decodifican y cada paquete NEC deformado que sigue
 * llega como señal suelta, así que la librería no puede informar una trama rota.
 */
#define OBS_ERR_SIN_PREAMBULO  0
#define OBS_PROTO_UNKNOWN      0   ///< UNKNOWN de IRremote (no se pudo decodificar)

/** Ráfaga de señales sueltas en curso: paquetes seguidos, sin preamble */
static struct {
    uint8_t       n;                 ///< señales en la ráfaga (0 = no hay ráfaga)
    bool          same;              ///< todas iguales a la primera (proto, addr, cmd)
    uint8_t       proto, addr, cmd;  ///< la primera
    unsigned long startMs, endMs;
    uint32_t      sumMs;             ///< suma de sus duraciones (ya contadas como ocupación)
} obsBurst;

/** Callback de la librería: solo encola, para no demorar la recepción ni los ACK. */
void obsCallback(const IRObsEvent& ev) {
    if (obsCount >= OBS_QUEUE_LEN) {
        obsLost++;
        return;
    }
    obsQueue[(obsHead + obsCount) % OBS_QUEUE_LEN] = ev;
    obsCount++;
}

void obsReset() {
    memset(obsLinks, 0, sizeof(obsLinks));
    obsLinkCount = 0;
    memset(&obsChan, 0, sizeof(obsChan));
    memset(&obsBurst, 0, sizeof(obsBurst));
    obsChan.sinceMs = obsChan.lastSummaryMs = millis();
}

/**
 * Cierra la ráfaga de señales sueltas en curso. Si parece una trama sin preamble (2 o más
 * señales distintas entre sí, o indescifrables), la informa como una trama rota
 * (motivo=sin_preambulo) y deja de contar sus señales como sueltas. Un control remoto con
 * la tecla apretada repite siempre la misma señal: sigue contando como suelta.
 */
void obsBurstClose() {
    if (obsBurst.n >= 2 && (!obsBurst.same || obsBurst.proto == OBS_PROTO_UNKNOWN)) {
        uint32_t span = obsBurst.endMs - obsBurst.startMs;
        obsChan.stray -= obsBurst.n;
        obsChan.err[OBS_ERR_SIN_PREAMBULO]++;
        // Como en una trama, también los gaps entre paquetes ocupan el canal
        if (span > obsBurst.sumMs) obsChan.busyMs += span - obsBurst.sumMs;
        if (obsLines) {
            char line[OBS_LINE_MAX];
            snprintf(line, sizeof(line), "[OBS] ERR t=%lu dur=%lu motivo=sin_preambulo paquetes=%u",
                     obsBurst.startMs, (unsigned long)span, obsBurst.n);
            Serial.println(line);
        }
    }
    obsBurst.n = 0;
}

/** Agrega una señal suelta a la ráfaga en curso (o empieza otra si pasó demasiado tiempo). */
void obsBurstAdd(const IRObsEvent& ev, uint32_t dur) {
    uint8_t proto = ev.info, addr = ev.frame.payload[0], cmd = ev.frame.payload[1];
    if (obsBurst.n > 0 && (long)(ev.startMs - obsBurst.endMs) > IRETH_PKT_TIMEOUT_MS) {
        obsBurstClose();
    }
    if (obsBurst.n == 0) {
        obsBurst.same    = true;
        obsBurst.proto   = proto;
        obsBurst.addr    = addr;
        obsBurst.cmd     = cmd;
        obsBurst.startMs = ev.startMs;
        obsBurst.sumMs   = 0;
    } else if (proto != obsBurst.proto || addr != obsBurst.addr || cmd != obsBurst.cmd) {
        obsBurst.same = false;
    }
    if (obsBurst.n < 255) obsBurst.n++;
    obsBurst.endMs  = ev.endMs;
    obsBurst.sumMs += dur;
}

ObsLink* obsLink(uint8_t src, uint8_t dst, bool create) {
    for (uint8_t i = 0; i < obsLinkCount; i++) {
        if (obsLinks[i].src == src && obsLinks[i].dst == dst) return &obsLinks[i];
    }
    if (!create || obsLinkCount >= OBS_LINKS) return nullptr;
    ObsLink* l = &obsLinks[obsLinkCount++];
    memset(l, 0, sizeof(*l));
    l->src = src;
    l->dst = dst;
    return l;
}

const char* obsTypeName(uint8_t type) {
    switch (type) {
        case IRETH_TYPE_DATA:   return "DATA";
        case IRETH_TYPE_ACK:    return "ACK";
        case IRETH_TYPE_NAK:    return "NAK";
        case IRETH_TYPE_BEACON: return "BEACON";
        default:                return "?";
    }
}

const char* obsErrName(uint8_t reason) {
    switch (reason) {
        case IRETH_ERR_HDR_TIMEOUT:     return "hdr_timeout";
        case IRETH_ERR_LEN_TIMEOUT:     return "len_timeout";
        case IRETH_ERR_LEN_INVALID:     return "len_invalido";
        case IRETH_ERR_PAYLOAD_TIMEOUT: return "payload_timeout";
        case IRETH_ERR_CS_TIMEOUT:      return "cs_timeout";
        case IRETH_ERR_END_INVALID:     return "end_invalido";
        case IRETH_ERR_CHECKSUM:        return "checksum";
        default:                        return "?";
    }
}

/** Clasifica un DATA (recibido o propio) y actualiza su enlace. */
const char* obsData(const IRObsEvent& ev) {
    const IRFrame& f = ev.frame;
    ObsLink* l = obsLink(f.src, f.dst, true);
    if (l == nullptr) return "sin_lugar";

    if (f.dst == IRETH_ADDR_BROADCAST) {
        if (l->open && l->seq == f.seq) {
            l->copies++;
            return "copia_bcast";
        }
        l->open = true;
        l->seq  = f.seq;
        l->data++;
        l->bytes += f.len;
        return "nueva";
    }

    const char* note;
    if (l->open && l->seq == f.seq) {
        // Mismo SEQ que el DATA anterior del enlace: el emisor no recibió el ACK
        l->retx++;
        if (l->acked) {
            l->ackLost++;
            note = "retx_ack_perdido";
        } else {
            note = "retx";
        }
    } else {
        if (l->open && !l->acked) l->noAck++;  // el anterior quedó sin ACK visible
        l->data++;
        l->bytes += f.len;
        note = "nueva";
    }
    l->open      = true;
    l->acked     = false;
    l->seq       = f.seq;
    l->dataEndMs = ev.endMs;
    return note;
}

/** Asocia un ACK con el DATA que confirma; lat = fin del DATA → fin del ACK (o -1). */
const char* obsAck(const IRObsEvent& ev, long& lat) {
    const IRFrame& f = ev.frame;
    ObsLink* l = obsLink(f.dst, f.src, false);  // el ACK va del destino del DATA a su origen
    lat = -1;
    if (l == nullptr || !l->open || l->seq != f.seq) return "ack_sin_data";
    if (l->acked) return "ack_repetido";
    l->acked = true;
    l->acks++;
    lat = (long)(ev.endMs - l->dataEndMs);
    l->ackLatSum += lat;
    return "ack";
}

void obsProcess(const IRObsEvent& ev) {
    uint32_t dur = ev.endMs - ev.startMs;
    const IRFrame& f = ev.frame;
    char line[OBS_LINE_MAX];
    int  n = 0;

    obsChan.busyMs   += dur;
    obsChan.lastActMs = ev.endMs;

    // Cualquier otro evento termina la ráfaga de señales sueltas (se informa antes, en orden)
    if (ev.kind != IRETH_OBS_STRAY) obsBurstClose();

    if (ev.kind == IRETH_OBS_RX || ev.kind == IRETH_OBS_TX) {
        bool own = (ev.kind == IRETH_OBS_TX);
        if (own) {
            obsChan.tx++;
            obsChan.ownMs += dur;
        } else {
            obsChan.rx++;
        }
        const char* note = "";
        long lat = -1;
        if (f.type == IRETH_TYPE_DATA)     note = obsData(ev);
        else if (f.type == IRETH_TYPE_ACK) note = obsAck(ev, lat);
        if (!obsLines) return;

        n = snprintf(line, sizeof(line),
                     "[OBS] %s t=%lu dur=%lu src=%X dst=%X tipo=%s seq=%u len=%u more=%u copia=%u nota=%s",
                     own ? "TX" : "RX", ev.startMs, (unsigned long)dur, f.src, f.dst,
                     obsTypeName(f.type), f.seq, f.len, (f.flags & IRETH_FLAG_MORE) ? 1 : 0,
                     IRETH_FLAG_COPY(f.flags), note);
        if (lat >= 0 && n > 0 && n < (int)sizeof(line)) {
            snprintf(line + n, sizeof(line) - n, " lat_ms=%ld", lat);
        }
    } else if (ev.kind == IRETH_OBS_ERR) {
        obsChan.err[ev.info & 0x07]++;
        if (!obsLines) return;
        n = snprintf(line, sizeof(line), "[OBS] ERR t=%lu dur=%lu motivo=%s paquetes=%u",
                     ev.startMs, (unsigned long)dur, obsErrName(ev.info), ev.pkts);
        // Solo los campos que alcanzaron a llegar antes del error
        if (ev.pkts >= 1 && n > 0 && n < (int)sizeof(line)) {
            n += snprintf(line + n, sizeof(line) - n, " src=%X dst=%X tipo=%s seq=%u",
                          f.src, f.dst, obsTypeName(f.type), f.seq);
        }
        if (ev.pkts >= 2 && n > 0 && n < (int)sizeof(line)) {
            snprintf(line + n, sizeof(line) - n, " len=%u", f.len);
        }
    } else if (ev.kind == IRETH_OBS_STRAY) {
        obsChan.stray++;
        obsBurstAdd(ev, dur);
        if (!obsLines) return;
        snprintf(line, sizeof(line), "[OBS] SUELTO t=%lu proto=%u addr=0x%02X cmd=0x%02X",
                 ev.startMs, ev.info, f.payload[0], f.payload[1]);
    } else {
        return;
    }
    Serial.println(line);
}

/** Procesa los eventos encolados por la librería. Se llama desde el loop y entre mensajes. */
void obsDrain() {
    while (obsCount > 0) {
        IRObsEvent ev = obsQueue[obsHead];
        obsHead = (obsHead + 1) % OBS_QUEUE_LEN;
        obsCount--;
        obsProcess(ev);
    }
    // Ráfaga de señales sueltas terminada: no llegó nada más en el tiempo de un paquete
    if (obsBurst.n > 0 && (long)(millis() - obsBurst.endMs) > IRETH_PKT_TIMEOUT_MS) {
        obsBurstClose();
    }
    if (obsLost > 0) {
        obsChan.lost += obsLost;
        Serial.print(F("[OBS] PERDIDOS n="));
        Serial.println(obsLost);
        obsLost = 0;
    }
}

/** Resumen del canal desde el último R: [CHAN], [CHAN-ERR] y un [LINK] por enlace. */
void obsSummary() {
    unsigned long now = millis();
    unsigned long win = now - obsChan.sinceMs;
    uint32_t errs = 0;
    for (uint8_t i = 0; i < 8; i++) errs += obsChan.err[i];
    char line[OBS_LINE_MAX];

    snprintf(line, sizeof(line),
             "[CHAN] t=%lu ventana_ms=%lu ocupado_pct=%.1f propio_pct=%.1f rx=%u tx=%u errores=%lu sueltos=%u perdidos=%lu",
             now, win, win ? 100.0f * obsChan.busyMs / win : 0.0f,
             win ? 100.0f * obsChan.ownMs / win : 0.0f,
             obsChan.rx, obsChan.tx, (unsigned long)errs, obsChan.stray, (unsigned long)obsChan.lost);
    Serial.println(line);

    snprintf(line, sizeof(line),
             "[CHAN-ERR] hdr_timeout=%u len_timeout=%u len_invalido=%u payload_timeout=%u cs_timeout=%u end_invalido=%u checksum=%u sin_preambulo=%u",
             obsChan.err[IRETH_ERR_HDR_TIMEOUT], obsChan.err[IRETH_ERR_LEN_TIMEOUT],
             obsChan.err[IRETH_ERR_LEN_INVALID], obsChan.err[IRETH_ERR_PAYLOAD_TIMEOUT],
             obsChan.err[IRETH_ERR_CS_TIMEOUT], obsChan.err[IRETH_ERR_END_INVALID],
             obsChan.err[IRETH_ERR_CHECKSUM], obsChan.err[OBS_ERR_SIN_PREAMBULO]);
    Serial.println(line);

    for (uint8_t i = 0; i < obsLinkCount; i++) {
        const ObsLink& l = obsLinks[i];
        bool pending = l.open && !l.acked && l.dst != IRETH_ADDR_BROADCAST;
        snprintf(line, sizeof(line),
                 "[LINK] %X>%X data=%u retx=%u copias=%u ack=%u ack_perdido=%u sin_ack=%u pendiente=%u bytes=%lu lat_ack_ms=%lu",
                 l.src, l.dst, l.data, l.retx, l.copies, l.acks, l.ackLost, l.noAck,
                 pending ? 1 : 0, (unsigned long)l.bytes,
                 l.acks ? (unsigned long)(l.ackLatSum / l.acks) : 0UL);
        Serial.println(line);
    }
    obsChan.lastSummaryMs = now;
}

/** Resumen automático cada OBS_SUMMARY_MS, solo si hubo actividad desde el anterior. */
void obsPeriodicSummary() {
    if (millis() - obsChan.lastSummaryMs < OBS_SUMMARY_MS) return;
    if ((long)(obsChan.lastActMs - obsChan.lastSummaryMs) > 0) {
        obsSummary();
    } else {
        obsChan.lastSummaryMs = millis();
    }
}

// ============================================================
// Helpers de visualización y menú
// ============================================================

void printMenu() {
    Serial.println(F(""));
    Serial.println(F("=== IREthernet Nodo 0x3 (ESP32) ==="));
    Serial.println(F("  B       → broadcast"));
    Serial.println(F("  1       → unicast a 0x1"));
    Serial.println(F("  2       → unicast a 0x2"));
    Serial.println(F("  A       → ráfaga (fuerza colisiones)"));
    Serial.println(F("  M <txt> → setear mensaje (ej: M HOLA DESDE ESP32)"));
    Serial.println(F("  C       → borrar mensaje (vuelve a contador)"));
    Serial.println(F("  T <d> <n> → prueba: n mensajes a d (1/2/3/B), X aborta"));
    Serial.println(F("  P <d> <n> → armar prueba (arranca con un GO), X desarma"));
    Serial.println(F("  G [s]   → GO: arranque coordinado en s seg (3-60, def 3)"));
    Serial.println(F("  O [0|1] → resumen del canal / apagar o prender líneas [OBS]"));
    Serial.println(F("  S       → estadísticas"));
    Serial.println(F("  R       → resetear estadísticas"));
    Serial.println(F("  ?       → este menú"));
    if (customMessage.length() > 0) {
        Serial.print(F("  [Mensaje activo]: \""));
        Serial.print(customMessage);
        Serial.println(F("\""));
    } else {
        Serial.println(F("  [Mensaje activo]: ninguno (modo contador)"));
    }
    Serial.println(F("===================================="));
}

/**
 * Envía un string largo fragmentándolo en tramas de hasta 8 bytes
 * (2 bytes de control APP_FRAG + MSG_ID/FRAG_IDX + hasta 6 bytes de texto por trama).
 */
bool sendStringFragmented(uint8_t dst, const String& text) {
    uint8_t totalLen = text.length();
    uint8_t offset = 0;
    uint8_t fragIndex = 0;
    uint8_t msgId = txMsgId++ & 0x0F;

    Serial.print(F("[APP-TX] Iniciando envío de string ("));
    Serial.print(totalLen);
    Serial.print(F(" bytes, msg="));
    Serial.print(msgId);
    Serial.print(F(") a dst=0x"));
    Serial.println(dst, HEX);

    while (offset < totalLen) {
        uint8_t chunk = totalLen - offset;
        if (chunk > APP_FRAG_TEXT_MAX) chunk = APP_FRAG_TEXT_MAX;

        bool isLast = (offset + chunk >= totalLen);
        uint8_t payload[IRETH_MAX_PAYLOAD];
        payload[0] = isLast ? APP_FRAG_END : APP_FRAG_CONT;
        payload[1] = (uint8_t)((msgId << 4) | (fragIndex & 0x0F));

        for (uint8_t i = 0; i < chunk; i++) {
            payload[APP_FRAG_HDR + i] = (uint8_t)text.charAt(offset + i);
        }

        Serial.print(F("[APP-TX] Fragmento "));
        Serial.print(fragIndex);
        Serial.print(F(" ("));
        Serial.print(chunk);
        Serial.print(F(" bytes) ["));
        Serial.print(isLast ? F("END") : F("CONT"));
        Serial.print(F("]: \""));
        for (uint8_t i = 0; i < chunk; i++) {
            Serial.print((char)payload[APP_FRAG_HDR + i]);
        }
        Serial.println(F("\""));

        bool ok = IREthernet.send(dst, payload, APP_FRAG_HDR + chunk, !isLast);
        if (!ok) {
            Serial.print(F("[APP-TX] !! Falló envío en fragmento "));
            Serial.println(fragIndex);
            return false;
        }

        offset += chunk;
        fragIndex++;
        if (!isLast) {
            delay(50); // breve pausa entre fragmentos
        }
    }

    if (dst == IRETH_ADDR_BROADCAST) {
        Serial.println(F("[APP-TX] ✅ String completo enviado (broadcast, sin confirmación)"));
    } else {
        Serial.println(F("[APP-TX] ✅ String completo enviado y confirmado!"));
    }
    return true;
}

/**
 * Envía el mensaje actual (custom string o contador de 1 byte).
 */
bool sendMessage(uint8_t dst) {
    if (customMessage.length() > 0) {
        return sendStringFragmented(dst, customMessage);
    }

    uint8_t payload[2] = { APP_DATA, txCounter++ };
    Serial.print(F("[APP] TX → dst=0x"));
    Serial.print(dst, HEX);
    Serial.print(F(" contador="));
    Serial.println(payload[1]);

    bool ok = IREthernet.send(dst, payload, 2);
    if (!ok) {
        Serial.println(F("[APP] !! TX fallida (sin ACK o max reintentos)"));
    }
    return ok;
}

/**
 * Responde con PONG a un PING recibido.
 */
void handlePing(uint8_t srcAddr) {
    Serial.print(F("[APP] PING de 0x"));
    Serial.println(srcAddr, HEX);

    uint8_t payload[1] = { APP_PONG };
    delay(50);
    IREthernet.send(srcAddr, payload, 1);
}

/**
 * Descarta un mensaje a medias, mostrando lo que se había acumulado.
 */
void discardReasm(ReasmSlot& slot, const __FlashStringHelper* reason) {
    slot.buf[slot.len] = '\0';
    Serial.print(F("[APP] ⚠️ Mensaje incompleto de 0x"));
    Serial.print(slot.src, HEX);
    Serial.print(F(" descartado ("));
    Serial.print(reason);
    Serial.print(F("). Tenía "));
    Serial.print(slot.len);
    Serial.print(F(" bytes: \""));
    Serial.print(slot.buf);
    Serial.println(F("\""));
    appMsgsDropped++;
    slot.active = false;
}

/**
 * Busca el reensamblado en curso del nodo src (nullptr si no hay ninguno).
 */
ReasmSlot* findReasm(uint8_t src) {
    for (uint8_t i = 0; i < REASM_SLOTS; i++) {
        if (reasm[i].active && reasm[i].src == src) return &reasm[i];
    }
    return nullptr;
}

/**
 * Obtiene un slot libre; si están todos ocupados, libera el más antiguo.
 */
ReasmSlot* allocReasm() {
    ReasmSlot* oldest = &reasm[0];
    for (uint8_t i = 0; i < REASM_SLOTS; i++) {
        if (!reasm[i].active) return &reasm[i];
        if (millis() - reasm[i].lastMs > millis() - oldest->lastMs) oldest = &reasm[i];
    }
    discardReasm(*oldest, F("sin buffers libres"));
    return oldest;
}

/**
 * Libera los mensajes a medias que dejaron de recibir fragmentos.
 */
void checkReasmTimeouts() {
    for (uint8_t i = 0; i < REASM_SLOTS; i++) {
        if (reasm[i].active && millis() - reasm[i].lastMs > REASM_TIMEOUT_MS) {
            discardReasm(reasm[i], F("timeout"));
        }
    }
}

/**
 * Agrega un fragmento al mensaje de su nodo origen, validando que sea el
 * siguiente esperado. Imprime el mensaje al recibir el último fragmento.
 */
void handleFragment(const IRFrame& frame) {
    if (frame.len < APP_FRAG_HDR) return;

    bool    isEnd     = (frame.payload[0] == APP_FRAG_END);
    uint8_t msgId     = frame.payload[1] >> 4;
    uint8_t fragIdx   = frame.payload[1] & 0x0F;
    uint8_t textBytes = frame.len - APP_FRAG_HDR;

    ReasmSlot* slot = findReasm(frame.src);

    if (fragIdx == 0) {
        // El fragmento 0 siempre inicia un mensaje nuevo: lo que hubiera a medias se descarta
        if (slot) {
            discardReasm(*slot, F("empezó otro mensaje"));
        } else {
            slot = allocReasm();
        }
        slot->active   = true;
        slot->src      = frame.src;
        slot->msgId    = msgId;
        slot->nextFrag = 0;
        slot->len      = 0;
    } else if (slot == nullptr || slot->msgId != msgId || slot->nextFrag != fragIdx) {
        // Falta un fragmento anterior o pertenece a otro mensaje: no se puede reconstruir
        Serial.print(F("[APP] ⚠️ Fragmento fuera de secuencia de 0x"));
        Serial.print(frame.src, HEX);
        Serial.print(F(" (msg="));
        Serial.print(msgId);
        Serial.print(F(" frag="));
        Serial.print(fragIdx);
        if (slot) {
            Serial.print(F(", se esperaba msg="));
            Serial.print(slot->msgId);
            Serial.print(F(" frag="));
            Serial.print(slot->nextFrag);
        }
        Serial.println(F("), descartado"));
        if (slot) discardReasm(*slot, F("fragmento fuera de secuencia"));
        return;
    }

    for (uint8_t i = 0; i < textBytes && slot->len < MAX_MSG_LEN; i++) {
        slot->buf[slot->len++] = (char)frame.payload[APP_FRAG_HDR + i];
    }
    slot->nextFrag++;
    slot->lastMs = millis();

    if (!isEnd) {
        Serial.print(F("   [Fragmento "));
        Serial.print(fragIdx);
        Serial.print(F(" de msg="));
        Serial.print(msgId);
        Serial.print(F(" acumulado: "));
        Serial.print(slot->len);
        Serial.println(F(" bytes]"));
        return;
    }

    slot->buf[slot->len] = '\0'; // terminador nulo
    appMsgsOk++;

    Serial.println(F("---------------------------------------------"));
    Serial.print(F("📩 [MENSAJE REENSAMBLADO] De nodo 0x"));
    Serial.print(frame.src, HEX);
    Serial.print(F(" ("));
    Serial.print(slot->len);
    Serial.print(F(" bytes, msg="));
    Serial.print(msgId);
    Serial.println(F("):"));

    Serial.print(F("   HEX:   "));
    for (uint8_t i = 0; i < slot->len; i++) {
        if ((uint8_t)slot->buf[i] < 0x10) Serial.print('0');
        Serial.print((uint8_t)slot->buf[i], HEX);
        Serial.print(' ');
    }
    Serial.println();

    Serial.print(F("   ASCII: \""));
    Serial.print(slot->buf);
    Serial.println(F("\""));
    Serial.println(F("---------------------------------------------"));

    slot->active = false; // liberar buffer
}

/**
 * Procesa un frame recibido y realiza el reensamblado si es fragmento.
 */
void handleFrame(const IRFrame& frame) {
    Serial.print(F("[APP] RX ← src=0x"));
    Serial.print(frame.src, HEX);
    Serial.print(F(" seq="));
    Serial.print(frame.seq);
    Serial.print(F(" len="));
    Serial.print(frame.len);
    Serial.print(F(" HEX: "));
    for (uint8_t i = 0; i < frame.len; i++) {
        if (frame.payload[i] < 0x10) Serial.print('0');
        Serial.print(frame.payload[i], HEX);
        Serial.print(' ');
    }
    Serial.println();

    if (frame.len == 0) return;

    uint8_t type = frame.payload[0];

    // Manejo de fragmentos de texto
    if (type == APP_FRAG_CONT || type == APP_FRAG_END) {
        handleFragment(frame);
        return;
    }

    // Ping / Pong / Contador simple
    if (type == APP_PING) {
        handlePing(frame.src);
    } else if (type == APP_DATA) {
        appDataRx++;
        Serial.print(F("   [Dato simple] Contador: "));
        if (frame.len > 1) Serial.println(frame.payload[1]);
        else Serial.println(F("N/A"));
    } else if (type == APP_GO && frame.dst == IRETH_ADDR_BROADCAST) {
        handleGo(frame);
    }
}

// ============================================================
// Procesamiento de comandos serie
// ============================================================

void printAppStats() {
    IREthernet.printStats();
    Serial.print(F("[APPSTATS] msgsOk="));
    Serial.print(appMsgsOk);
    Serial.print(F(" msgsDropped="));
    Serial.print(appMsgsDropped);
    Serial.print(F(" dataRx="));
    Serial.println(appDataRx);
}

void resetAppStats() {
    IREthernet.resetStats();
    appMsgsOk = appMsgsDropped = appDataRx = 0;
}

// ============================================================
// Arranque coordinado (GO)
// ============================================================

/**
 * Registra la referencia de tiempo de un GO y, si hay una corrida armada, programa su
 * inicio a s segundos de esa referencia. Emisor y receptores calculan la misma
 * referencia (fin de la primera copia del broadcast), así que arrancan juntos.
 */
void scheduleGo(unsigned long ref, uint8_t s, uint8_t src, uint8_t copy) {
    goRefMs = ref;
    Serial.print(F("[GO] origen=0x"));
    Serial.print(src, HEX);
    Serial.print(F(" copia="));
    Serial.print(copy);
    Serial.print(F(" ref_ms="));
    Serial.print(ref);
    Serial.print(F(" inicio_en_ms="));
    Serial.print((long)(ref + s * 1000UL - millis()));
    if (runArmed) {
        runStartMs = ref + s * 1000UL;
        runPending = true;
        Serial.println(F(" corrida=armada"));
    } else {
        Serial.println(F(" corrida=ninguna"));
    }
}

void handleGo(const IRFrame& frame) {
    uint8_t s = (frame.len > 1) ? frame.payload[1] : GO_MIN_S;
    scheduleGo(IREthernet.bcastRefMs(frame), s, frame.src, IRETH_FLAG_COPY(frame.flags));
}

/** Emite el GO (una trama broadcast, con sus copias) y programa la corrida propia. */
void sendGo(uint8_t s) {
    uint8_t payload[2] = { APP_GO, s };
    Serial.print(F("[GO] Emitiendo GO, inicio en "));
    Serial.print(s);
    Serial.println(F(" s"));
    if (IREthernet.send(IRETH_ADDR_BROADCAST, payload, 2)) {
        scheduleGo(IREthernet.lastBcastRefMs, s, MY_ADDR, 0);
    } else {
        Serial.println(F("[GO] !! No se pudo emitir (canal ocupado)"));
    }
}

/**
 * Prueba automática: envía n mensajes (string custom o contador) a dst y resume
 * entregas, tiempo y goodput. Entre mensajes sigue atendiendo la recepción.
 * byGo: la arrancó un GO (informa cuánto después de la referencia común arrancó).
 */
void runTest(uint8_t dst, uint16_t n, bool byGo) {
    uint16_t msgBytes = customMessage.length() > 0 ? customMessage.length() : 1;
    resetAppStats();
    Serial.print(F("[TEST] inicio dst=0x"));
    Serial.print(dst, HEX);
    Serial.print(F(" n="));
    Serial.print(n);
    Serial.print(F(" bytes/msg="));
    Serial.print(msgBytes);
    if (byGo) {
        Serial.print(F(" t_go_ms="));
        Serial.print(millis() - goRefMs);
    }
    Serial.println();

    unsigned long t0 = millis();
    uint16_t sent = 0, ok = 0;
    for (uint16_t i = 0; i < n; i++) {
        if (Serial.available() && (Serial.peek() == 'X' || Serial.peek() == 'x')) {
            Serial.read();
            Serial.println(F("[TEST] abortado"));
            break;
        }
        sent++;
        if (sendMessage(dst)) ok++;

        IRFrame f;
        while (IREthernet.receive(f)) {
            if (f.type == IRETH_TYPE_DATA) handleFrame(f);
        }
        obsDrain();  // solo en C: lo que observó durante el envío
    }
    unsigned long ms = millis() - t0;

    Serial.print(F("[TEST] fin dst=0x"));
    Serial.print(dst, HEX);
    Serial.print(F(" enviados="));
    Serial.print(sent);
    Serial.print(F(" ok="));
    Serial.print(ok);
    Serial.print(F(" ms="));
    Serial.print(ms);
    Serial.print(F(" goodput_Bps="));
    Serial.println(ms > 0 ? (float)ok * msgBytes * 1000.0f / ms : 0.0f, 2);
    printAppStats();
}

/**
 * Lee "<letra> <d> <n>" (T y P), con d = 1/2/3/B. Imprime el uso si está mal escrito.
 */
bool parseRunArgs(const String& cmd, uint8_t& dst, uint16_t& n) {
    if (cmd.length() >= 5 && cmd.charAt(1) == ' ' && cmd.charAt(3) == ' ') {
        char d = cmd.charAt(2);
        dst = (d == 'B' || d == 'b') ? IRETH_ADDR_BROADCAST : (uint8_t)(d - '0');
        long v = cmd.substring(4).toInt();
        if (v > 0 && (dst == IRETH_ADDR_BROADCAST || (dst >= 1 && dst <= 3))) {
            n = (uint16_t)v;
            return true;
        }
    }
    Serial.println(F("[APP] Uso: T|P <d> <n>  (ej: T 2 20, P B 10)"));
    return false;
}

void processCommand(const String& cmd) {
    if (cmd.length() == 0) return;

    char firstChar = cmd.charAt(0);

    if (firstChar == 'M' || firstChar == 'm') {
        if (cmd.length() > 2 && cmd.charAt(1) == ' ') {
            customMessage = cmd.substring(2);
        } else if (cmd.length() > 1) {
            customMessage = cmd.substring(1);
        }
        if (customMessage.length() > MAX_MSG_LEN) {
            customMessage.remove(MAX_MSG_LEN);
            Serial.print(F("[APP] Mensaje truncado al máximo de "));
            Serial.print(MAX_MSG_LEN);
            Serial.println(F(" bytes"));
        }
        Serial.print(F("[APP] Mensaje seteado: \""));
        Serial.print(customMessage);
        Serial.print(F("\" ("));
        Serial.print(customMessage.length());
        Serial.println(F(" bytes)"));
        return;
    }

    if (firstChar == 'C' || firstChar == 'c') {
        customMessage = "";
        Serial.println(F("[APP] Mensaje borrado. Modo contador activado."));
        return;
    }

    if (firstChar == 'T' || firstChar == 't') {
        uint8_t dst;
        uint16_t n;
        if (parseRunArgs(cmd, dst, n)) runTest(dst, n, false);
        return;
    }

    if (firstChar == 'P' || firstChar == 'p') {
        // Armar la corrida: queda esperando un GO (propio o de otro nodo)
        if (parseRunArgs(cmd, runDst, runN)) {
            runArmed   = true;
            runPending = false;
            Serial.print(F("[TEST] armada dst=0x"));
            Serial.print(runDst, HEX);
            Serial.print(F(" n="));
            Serial.print(runN);
            Serial.println(F(" (esperando GO)"));
        }
        return;
    }

    if (firstChar == 'G' || firstChar == 'g') {
        long s = (cmd.length() > 2) ? cmd.substring(2).toInt() : GO_MIN_S;
        if (s < GO_MIN_S || s > GO_MAX_S) {
            Serial.println(F("[APP] Uso: G [s]  (s = 3-60 segundos hasta el inicio)"));
            return;
        }
        sendGo((uint8_t)s);
        return;
    }

    if (firstChar == 'X' || firstChar == 'x') {
        // Durante una corrida, X la aborta desde runTest(); acá solo desarma
        if (runArmed) {
            runArmed = runPending = false;
            Serial.println(F("[TEST] corrida armada cancelada"));
        } else {
            Serial.println(F("[APP] No hay corrida armada"));
        }
        return;
    }

    if (firstChar == 'O' || firstChar == 'o') {
        // Observador del canal (solo en el nodo C): O = resumen, O 0 / O 1 = líneas [OBS]
        if (cmd.length() > 2) {
            obsLines = (cmd.charAt(2) != '0');
            Serial.print(F("[APP] Líneas [OBS] "));
            Serial.println(obsLines ? F("activadas") : F("desactivadas"));
        } else {
            obsDrain();
            obsSummary();
        }
        return;
    }

    if (firstChar == 'S' || firstChar == 's') {
        printAppStats();
        return;
    }

    if (firstChar == 'R' || firstChar == 'r') {
        resetAppStats();
        obsDrain();
        obsReset();  // en C, R también abre una ventana nueva del observador
        Serial.println(F("[APP] Estadísticas reseteadas"));
        return;
    }

    if (firstChar == 'B' || firstChar == 'b') {
        Serial.println(F("[APP] Enviando BROADCAST..."));
        sendMessage(IRETH_ADDR_BROADCAST);
    } else if (firstChar == '1') {
        Serial.println(F("[APP] Enviando a nodo 0x1..."));
        sendMessage(0x1);
    } else if (firstChar == '2') {
        Serial.println(F("[APP] Enviando a nodo 0x2..."));
        sendMessage(0x2);
    } else if (firstChar == '3') {
        Serial.println(F("[APP] Enviando a nodo 0x3 (loopback)..."));
        sendMessage(0x3);
    } else if (firstChar == 'A' || firstChar == 'a') {
        Serial.println(F("[APP] Rafaga: broadcast + 0x1 + 0x2"));
        sendMessage(IRETH_ADDR_BROADCAST);
        sendMessage(0x1);
        sendMessage(0x2);
    } else if (firstChar == '?') {
        printMenu();
    } else {
        Serial.print(F("[APP] Comando desconocido: '"));
        Serial.print(cmd);
        Serial.println(F("'. Usa '?' para ayuda."));
    }
}

// ============================================================
// Terminal web (core 0)
// ============================================================
#if WIFI_ENABLED

static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="es">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>IREthernet J4 · Monitor del Canal IR y Métricas (ESP32)</title>
<style>
:root{
  --bg:#0d1117;--panel:#161b22;--card:#1c2128;--border:#30363d;
  --fg:#e6edf3;--dim:#8b949e;--ok:#3fb950;--warn:#d29922;--err:#f85149;
  --acc:#58a6ff;--purp:#bc8cff;--cyan:#39c5cf;
}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--fg);font:13px/1.45 system-ui,-apple-system,sans-serif}
header{display:flex;align-items:center;gap:10px;padding:10px 16px;background:var(--panel);border-bottom:1px solid var(--border);flex-wrap:wrap;position:sticky;top:0;z-index:10}
h1{font-size:15.5px;margin:0;font-weight:700;letter-spacing:.2px}
.badge{display:inline-flex;align-items:center;gap:6px;padding:3px 10px;border-radius:12px;font-size:12px;background:var(--card);border:1px solid var(--border)}
#dot{width:9px;height:9px;border-radius:50%;background:var(--err)}
#dot.on{background:var(--ok);box-shadow:0 0 8px var(--ok)}
.sp{flex:1}
button{font:inherit;color:var(--fg);background:var(--card);border:1px solid var(--border);border-radius:6px;padding:5px 10px;cursor:pointer;display:inline-flex;align-items:center;gap:5px;transition:background .15s,border-color .15s}
button:hover{background:#262c36;border-color:var(--acc)}
button.pri{background:#1f6feb;border-color:#388bfd;font-weight:600}
button.pri:hover{background:#388bfd}
button.sim{background:#238636;border-color:#2ea043;font-weight:600}
button.sim:hover{background:#2ea043}
button.danger{background:#3d1a1a;border-color:#f85149;color:#ffaba8}
.container{max-width:1460px;margin:0 auto;padding:12px;display:flex;flex-direction:column;gap:12px}
.grid-kpi{display:grid;grid-template-columns:repeat(auto-fit,minmax(170px,1fr));gap:10px}
.kpi{background:var(--panel);border:1px solid var(--border);border-radius:8px;padding:10px 12px;display:flex;flex-direction:column;gap:3px}
.kpi .lbl{color:var(--dim);font-size:11px;text-transform:uppercase;letter-spacing:.35px;display:flex;justify-content:space-between;gap:4px}
.kpi .val{font-size:21px;font-weight:700;font-variant-numeric:tabular-nums}
.kpi .sub{font-size:11px;color:var(--dim)}
.grid-2{display:grid;grid-template-columns:repeat(auto-fit,minmax(440px,1fr));gap:12px}
.box{background:var(--panel);border:1px solid var(--border);border-radius:8px;padding:12px;display:flex;flex-direction:column;gap:10px}
.box-h{display:flex;align-items:center;justify-content:space-between;gap:8px;border-bottom:1px solid var(--border);padding-bottom:7px;flex-wrap:wrap}
.box-h h2{font-size:13.5px;margin:0;font-weight:600}
.tag{font-size:11px;color:var(--dim)}
canvas{width:100%;height:205px;background:#090d12;border-radius:6px;border:1px solid #21262d}
table{width:100%;border-collapse:collapse;font-size:12px}
th,td{padding:5px 8px;text-align:left;border-bottom:1px solid #21262d;font-variant-numeric:tabular-nums}
th{color:var(--dim);font-weight:600;background:var(--card);position:sticky;top:0}
.tbl-wrap{max-height:230px;overflow-y:auto;border:1px solid #21262d;border-radius:6px}
.pill{display:inline-block;padding:1px 7px;border-radius:10px;font-size:10.5px;font-weight:600;white-space:nowrap}
.pill.ok{background:rgba(63,185,80,.15);color:var(--ok);border:1px solid rgba(63,185,80,.4)}
.pill.warn{background:rgba(210,153,34,.15);color:var(--warn);border:1px solid rgba(210,153,34,.4)}
.pill.err{background:rgba(248,81,73,.15);color:var(--err);border:1px solid rgba(248,81,73,.4)}
.pill.info{background:rgba(88,166,255,.15);color:var(--acc);border:1px solid rgba(88,166,255,.4)}
.pill.purp{background:rgba(188,140,255,.15);color:var(--purp);border:1px solid rgba(188,140,255,.4)}
.err-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(125px,1fr));gap:7px}
.err-chip{background:var(--card);border:1px solid var(--border);border-radius:6px;padding:6px 8px;display:flex;justify-content:space-between;align-items:center;font-size:11.5px}
.err-chip span{color:var(--dim)}
.err-chip strong{font-size:14px;font-variant-numeric:tabular-nums}
#log{height:210px;overflow-y:auto;margin:0;padding:8px 10px;background:#090d12;border:1px solid #21262d;border-radius:6px;font:11.5px/1.4 ui-monospace,Consolas,monospace;white-space:pre-wrap;word-break:break-all}
#log div{display:flex;gap:8px}
#log .t{color:var(--dim);min-width:7.5ch;text-align:right;flex:none}
.ir{color:var(--acc)}.obs{color:var(--cyan)}.app{color:var(--fg)}.test{color:var(--warn)}.err{color:var(--err)}.web{color:var(--dim)}
.legend{display:flex;gap:10px;font-size:11px;color:var(--dim);flex-wrap:wrap}
.legend span{display:inline-flex;align-items:center;gap:4px}
.legend i{width:10px;height:3px;display:inline-block;border-radius:2px}
</style>
</head>
<body>
<header>
  <h1>IREthernet J4 &middot; Monitor del Canal IR y M&eacute;tricas (ESP32)</h1>
  <span class="badge"><span id="dot"></span><span id="stt">desconectado</span></span>
  <span class="badge" id="durBadge">Ventana: 0.0 s</span>
  <span class="badge" style="color:var(--cyan);border-color:rgba(57,197,207,.4)">Solo Lectura (Pasivo WiFi)</span>
  <span class="sp"></span>
  <button onclick="clearView()" class="danger" title="Limpia solo la vista del navegador">Limpiar Vista</button>
  <button onclick="saveSnapshot()" title="Guarda una fila resumen para el CSV">Guardar Corrida (<span id="savedCnt">0</span>)</button>
  <button onclick="exportCSV()" class="pri" title="Descarga CSV con las m&eacute;tricas recolectadas">Exportar CSV</button>
</header>

<div class="container">
  <!-- KPIs principales alimentados por [OBS], [CHAN], [CHAN-ERR] y [LINK] -->
  <div class="grid-kpi">
    <div class="kpi">
      <div class="lbl"><span>Ocupaci&oacute;n del Canal</span><span class="pill info">F&iacute;sica</span></div>
      <div class="val" id="k_occ" style="color:var(--cyan)">0.0%</div>
      <div class="sub" id="k_occ_sub">Propio C: 0.0% &middot; Ventana 0.0 s</div>
    </div>
    <div class="kpi">
      <div class="lbl"><span>&Eacute;xito Enlace (p_rt)</span><span class="pill ok">ARQ</span></div>
      <div class="val" id="k_prt" style="color:var(--ok)">100.0%</div>
      <div class="sub" id="k_prt_sub">0 ACK / 0 intentos unicast</div>
    </div>
    <div class="kpi">
      <div class="lbl"><span>Reintentos / ACK Perd.</span><span class="pill warn">Enlace</span></div>
      <div class="val" id="k_ret">0.00 /trama</div>
      <div class="sub" id="k_ackloss_sub">Retx: 0 &middot; ACK perdido: 0 (0.0%)</div>
    </div>
    <div class="kpi">
      <div class="lbl"><span>Colisiones / Errores</span><span class="pill err">Canal IR</span></div>
      <div class="val" id="k_err" style="color:var(--err)">0</div>
      <div class="sub" id="k_err_sub">Sin pre&aacute;mbulo: 0 &middot; Sueltos: 0</div>
    </div>
    <div class="kpi">
      <div class="lbl"><span>Latencia DATA &rarr; ACK</span><span class="pill info">Timing</span></div>
      <div class="val" id="k_lat" style="color:var(--warn)">0 ms</div>
      <div class="sub" id="k_lat_sub">Promedio en enlaces unicast</div>
    </div>
    <div class="kpi">
      <div class="lbl"><span>Equidad de Jain (J)</span><span class="pill purp">MAC</span></div>
      <div class="val" id="k_jain" style="color:var(--purp)">1.000</div>
      <div class="sub" id="k_jain_sub">Reparto entre nodos emisores</div>
    </div>
    <div class="kpi">
      <div class="lbl"><span>Throughput (S) / Carga (G)</span><span class="pill info">MAC</span></div>
      <div class="val" id="k_mac" style="color:var(--acc)">S=0.00</div>
      <div class="sub" id="k_mac_sub">G=0.00 &middot; Goodput: 0.00 B/s</div>
    </div>
    <div class="kpi">
      <div class="lbl"><span>Tramas V&aacute;lidas</span><span class="pill ok">Observador</span></div>
      <div class="val" id="k_frm">0</div>
      <div class="sub" id="k_frm_sub">RX: 0 &middot; TX(C): 0 &middot; 0 B</div>
    </div>
  </div>

  <!-- Enlaces [LINK] y Desglose de Colisiones/Errores [CHAN-ERR] -->
  <div class="grid-2">
    <div class="box">
      <div class="box-h">
        <h2>Enlaces Observados ([LINK] s&rarr;d)</h2>
        <span class="tag" id="linkCountTag">Sin enlaces activos</span>
      </div>
      <div class="tbl-wrap">
        <table>
          <thead>
            <tr>
              <th>Enlace</th>
              <th>DATA</th>
              <th>Retx</th>
              <th>ACK</th>
              <th>ACK perd.</th>
              <th>Sin ACK</th>
              <th>p_rt</th>
              <th>Bytes</th>
              <th>Lat. ACK</th>
            </tr>
          </thead>
          <tbody id="linkTableBody">
            <tr><td colspan="9" style="text-align:center;color:var(--dim);padding:18px">Esperando tramas en el canal IR...</td></tr>
          </tbody>
        </table>
      </div>
    </div>

    <div class="box">
      <div class="box-h">
        <h2>Colisiones, Tramas Rotas y Ruido ([CHAN-ERR])</h2>
        <span class="tag" id="errSummaryTag">PER estimado: 0.0%</span>
      </div>
      <div class="err-grid" id="errGrid">
        <div class="err-chip"><span>sin_preambulo</span><strong id="e_sin_preambulo" style="color:var(--err)">0</strong></div>
        <div class="err-chip"><span>checksum</span><strong id="e_checksum">0</strong></div>
        <div class="err-chip"><span>hdr_timeout</span><strong id="e_hdr_timeout">0</strong></div>
        <div class="err-chip"><span>len_timeout</span><strong id="e_len_timeout">0</strong></div>
        <div class="err-chip"><span>len_invalido</span><strong id="e_len_invalido">0</strong></div>
        <div class="err-chip"><span>payload_timeout</span><strong id="e_payload_timeout">0</strong></div>
        <div class="err-chip"><span>cs_timeout</span><strong id="e_cs_timeout">0</strong></div>
        <div class="err-chip"><span>end_invalido</span><strong id="e_end_invalido">0</strong></div>
        <div class="err-chip"><span>sueltos (ruido)</span><strong id="e_sueltos" style="color:var(--warn)">0</strong></div>
        <div class="err-chip"><span>perdidos cola</span><strong id="e_perdidos">0</strong></div>
      </div>
      <div class="tag">Nota: <strong>sin_preambulo</strong> detecta r&aacute;fagas de colisi&oacute;n simult&aacute;nea; <strong>sueltos</strong> detecta controles remotos o ruido IR ajeno.</div>
    </div>
  </div>

  <!-- 4 Diagramas Temporales -->
  <div class="grid-2">
    <div class="box">
      <div class="box-h">
        <h2>Evoluci&oacute;n: &Eacute;xito Enlace p_rt (%), Ocupaci&oacute;n (%) y PER (%)</h2>
        <div class="legend">
          <span><i style="background:#3fb950"></i>p_rt (%)</span>
          <span><i style="background:#39c5cf"></i>Ocupado (%)</span>
          <span><i style="background:#f85149"></i>PER (%)</span>
        </div>
      </div>
      <canvas id="chartPdr" width="640" height="205"></canvas>
    </div>

    <div class="box">
      <div class="box-h">
        <h2>Evoluci&oacute;n: Tramas V&aacute;lidas, Retransmisiones y Colisiones</h2>
        <div class="legend">
          <span><i style="background:#58a6ff"></i>V&aacute;lidas (RX+TX)</span>
          <span><i style="background:#d29922"></i>Retransmisiones</span>
          <span><i style="background:#f85149"></i>Errores/Colis.</span>
        </div>
      </div>
      <canvas id="chartTraffic" width="640" height="205"></canvas>
    </div>

    <div class="box">
      <div class="box-h">
        <h2>Evoluci&oacute;n: Latencia DATA&rarr;ACK (ms) y P&eacute;rdida de ACK (%)</h2>
        <div class="legend">
          <span><i style="background:#d29922"></i>Lat. ACK (ms, izq)</span>
          <span><i style="background:#f85149"></i>P&eacute;rd. ACK (%, der)</span>
        </div>
      </div>
      <canvas id="chartLat" width="640" height="205"></canvas>
    </div>

    <div class="box">
      <div class="box-h">
        <h2>Acceso al Medio (MAC): Throughput (S) vs Carga Ofrecida (G)</h2>
        <div class="legend">
          <span><i style="background:#3fb950"></i>CSMA (a=0.12)</span>
          <span><i style="background:#d29922"></i>ALOHA Ran. (&infin;)</span>
          <span><i style="background:#bc8cff"></i>ALOHA Ran. (N=3)</span>
          <span><i style="background:#8b949e"></i>ALOHA Puro</span>
          <span><i style="background:#58a6ff"></i>Medido (G, S)</span>
        </div>
      </div>
      <canvas id="chartMac" width="640" height="205"></canvas>
    </div>
  </div>

  <!-- Inspector de Eventos [OBS] y Consola en Vivo -->
  <div class="grid-2">
    <div class="box">
      <div class="box-h">
        <h2>Inspector de Tramas y Eventos ([OBS])</h2>
        <span class="tag" id="obsCountTag">0 eventos</span>
      </div>
      <div class="tbl-wrap" style="max-height:220px">
        <table>
          <thead>
            <tr>
              <th>t (s)</th>
              <th>Ev.</th>
              <th>Origen &rarr; Dest.</th>
              <th>Tipo</th>
              <th>SEQ</th>
              <th>LEN</th>
              <th>Flags</th>
              <th>Nota / Motivo</th>
              <th>Dur / Lat</th>
            </tr>
          </thead>
          <tbody id="obsTableBody">
            <tr><td colspan="9" style="text-align:center;color:var(--dim);padding:18px">Sin eventos [OBS] todav&iacute;a.</td></tr>
          </tbody>
        </table>
      </div>
    </div>

    <div class="box">
      <div class="box-h">
        <h2>Registro en Vivo de Nodo C (WebSocket :81)</h2>
        <div style="display:flex;gap:10px;align-items:center;flex-wrap:wrap">
          <span id="cnt" class="tag">0 l&iacute;neas</span>
          <label style="font-size:11px;color:var(--dim)"><input type="checkbox" id="hideDbg" checked> Ocultar [DEBUG]</label>
          <label style="font-size:11px;color:var(--dim)"><input type="checkbox" id="auto" checked> Auto-scroll</label>
          <button id="clrLog" style="padding:2px 8px;font-size:11px">Limpiar</button>
        </div>
      </div>
      <pre id="log"></pre>
    </div>
  </div>
</div>

<script>
const logEl = document.getElementById('log'), autoEl = document.getElementById('auto'),
      hideDbgEl = document.getElementById('hideDbg'), dotEl = document.getElementById('dot'),
      sttEl = document.getElementById('stt'), cntEl = document.getElementById('cnt');

const T_FRAME_SEC = 1.4;
const MAX_PTS = 120;
let ws = null, logLines = 0, savedRuns = [];

function escHtml(s) {
  return String(s == null ? '' : s)
    .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
}

function nodeLbl(h) {
  const s = String(h || '').toUpperCase();
  if (s === '1') return '0x1 (A)';
  if (s === '2') return '0x2 (B)';
  if (s === '3') return '0x3 (C)';
  if (s === 'F') return '0xF (Bcast)';
  return s ? ('0x' + s) : '—';
}

function parseKV(str) {
  const out = {};
  const re = /([a-zA-Z0-9_]+)=([^\s]+)/g;
  let m;
  while ((m = re.exec(str)) !== null) out[m[1]] = m[2];
  return out;
}

// Estado del monitor reconstruido 100% a partir de las líneas de texto de interfaz_serie.md
let state = null;
let tsData = null;

function initState() {
  state = {
    tFirstMs: 0, tLastMs: 0,
    ventanaMs: 0, ocupadoPct: 0, propioPct: 0,
    rx: 0, tx: 0, errores: 0, sueltos: 0, perdidos: 0,
    durBusyMs: 0, durSelfMs: 0,
    hasChanSummary: false,
    errMap: {
      hdr_timeout: 0, len_timeout: 0, len_invalido: 0,
      payload_timeout: 0, cs_timeout: 0, end_invalido: 0,
      checksum: 0, sin_preambulo: 0
    },
    links: {},    // key "1>2" -> {data, retx, copias, ack, ack_perdido, sin_ack, pendiente, bytes, lat_ack_ms, latSum, latCnt}
    obsFeed: [],  // últimas 30 líneas [OBS]
    obsTotal: 0,
    lastSig: ''
  };
  tsData = { t: [], prt: [], occ: [], per: [], valid: [], retx: [], err: [], lat: [], ackLoss: [], G: [], S: [] };
}
initState();

function getLink(key) {
  if (!state.links[key]) {
    state.links[key] = {
      key, data: 0, retx: 0, copias: 0, ack: 0, ack_perdido: 0,
      sin_ack: 0, pendiente: 0, bytes: 0, lat_ack_ms: 0, latSum: 0, latCnt: 0
    };
  }
  return state.links[key];
}

function clsLog(s) {
  if (/!!|⚠|ERROR|fallid|descartad|ERR motivo=/i.test(s)) return 'err';
  if (s.startsWith('[OBS]') || s.startsWith('[CHAN') || s.startsWith('[LINK]')) return 'obs';
  if (s.startsWith('[IRETH]')) return 'ir';
  if (s.startsWith('[TEST]') || s.startsWith('[GO]')) return 'test';
  if (s.startsWith('[WEB]') || s.startsWith('[SYS]')) return 'web';
  return 'app';
}

function addLogLine(ms, s) {
  if (hideDbgEl.checked && (s.startsWith('[DEBUG RX]') || s.startsWith('[DEBUG TX]'))) return;
  const d = document.createElement('div'), t = document.createElement('span'), x = document.createElement('span');
  t.className = 't'; t.textContent = (ms / 1000).toFixed(3);
  x.className = clsLog(s); x.textContent = s;
  d.append(t, x);
  logEl.appendChild(d);
  logLines++;
  while (logEl.childElementCount > 1500) logEl.firstChild.remove();
  cntEl.textContent = logLines + ' líneas';
  if (autoEl.checked) logEl.scrollTop = logEl.scrollHeight;
}

logEl.addEventListener('scroll', () => {
  autoEl.checked = logEl.scrollTop + logEl.clientHeight >= logEl.scrollHeight - 4;
});
document.getElementById('clrLog').onclick = () => {
  logEl.textContent = ''; logLines = 0; cntEl.textContent = '0 líneas';
};

function clearView() {
  initState();
  renderAll();
}

function processLine(ms, line) {
  addLogLine(ms, line);

  if (line.includes('[APP] Estadísticas reseteadas')) {
    initState();
    renderAll();
    return;
  }

  let updated = false;

  if (line.startsWith('[OBS] ')) {
    const rest = line.slice(6);
    const kind = rest.split(' ')[0];
    const kv = parseKV(rest);
    const tMs = +(kv.t || ms || 0);
    if (tMs > 0) {
      if (state.tFirstMs === 0) state.tFirstMs = tMs;
      if (tMs > state.tLastMs) state.tLastMs = tMs;
    }

    if (kind === 'RX' || kind === 'TX') {
      const dur = +(kv.dur || 0);
      const src = (kv.src || '').toUpperCase();
      const dst = (kv.dst || '').toUpperCase();
      const tipo = kv.tipo || 'DATA';
      const nota = kv.nota || '';
      const len = +(kv.len || 0);
      const lat = kv.lat_ms != null ? +kv.lat_ms : null;

      if (kind === 'RX') state.rx++; else state.tx++;
      state.durBusyMs += dur;
      if (kind === 'TX') state.durSelfMs += dur;

      if (tipo === 'DATA' && src && dst) {
        const lk = getLink(`${src}>${dst}`);
        if (nota === 'nueva') {
          if (lk.pendiente && dst !== 'F') lk.sin_ack++;
          lk.data++;
          lk.bytes += len;
          if (dst !== 'F') lk.pendiente = 1;
        } else if (nota === 'retx') {
          lk.retx++;
        } else if (nota === 'retx_ack_perdido') {
          lk.retx++;
          lk.ack_perdido++;
        } else if (nota === 'copia_bcast') {
          lk.copias++;
        }
      } else if (tipo === 'ACK' && src && dst) {
        // En ACK, el enlace es del DATA confirmado: dst -> src
        const lk = getLink(`${dst}>${src}`);
        if (nota === 'ack') {
          lk.ack++;
          lk.pendiente = 0;
          if (lat != null) {
            lk.latSum += lat;
            lk.latCnt++;
            lk.lat_ack_ms = Math.round(lk.latSum / lk.latCnt);
          }
        }
      }

      state.obsTotal++;
      state.obsFeed.unshift({
        t: tMs / 1000, ev: kind, src, dst, tipo,
        seq: kv.seq ?? '—', len, more: kv.more === '1', copia: +(kv.copia || 0),
        nota, durLat: lat != null ? `${dur} ms / ACK ${lat} ms` : `${dur} ms`
      });
      updated = true;
    } else if (kind === 'ERR') {
      const mot = kv.motivo || 'error';
      const pkts = +(kv.paquetes || 0);
      const dur = +(kv.dur || 0);
      state.errores++;
      state.durBusyMs += dur;
      if (mot in state.errMap) state.errMap[mot]++;
      if (mot === 'sin_preambulo' && pkts > 0) {
        state.sueltos = Math.max(0, state.sueltos - pkts);
      }
      state.obsTotal++;
      state.obsFeed.unshift({
        t: tMs / 1000, ev: 'ERR',
        src: (kv.src || '').toUpperCase(), dst: (kv.dst || '').toUpperCase(),
        tipo: kv.tipo || 'ERR', seq: kv.seq ?? '—', len: kv.len ?? 0,
        more: false, copia: 0, nota: `${mot} (${pkts} pkt)`, durLat: `${dur} ms`
      });
      updated = true;
    } else if (kind === 'SUELTO') {
      state.sueltos++;
      state.durBusyMs += 67;
      state.obsTotal++;
      state.obsFeed.unshift({
        t: tMs / 1000, ev: 'SUELTO', src: '', dst: '', tipo: 'IR',
        seq: '—', len: 0, more: false, copia: 0,
        nota: `proto=${kv.proto} addr=${kv.addr} cmd=${kv.cmd}`, durLat: '~67 ms'
      });
      updated = true;
    } else if (kind === 'PERDIDOS') {
      state.perdidos += +(kv.n || 0);
      updated = true;
    }

    if (state.obsFeed.length > 30) state.obsFeed.length = 30;
  } else if (line.startsWith('[CHAN] ')) {
    const kv = parseKV(line.slice(7));
    state.hasChanSummary = true;
    if (kv.ventana_ms != null) state.ventanaMs = +kv.ventana_ms;
    if (kv.ocupado_pct != null) state.ocupadoPct = +kv.ocupado_pct;
    if (kv.propio_pct != null) state.propioPct = +kv.propio_pct;
    if (kv.rx != null) state.rx = +kv.rx;
    if (kv.tx != null) state.tx = +kv.tx;
    if (kv.errores != null) state.errores = +kv.errores;
    if (kv.sueltos != null) state.sueltos = +kv.sueltos;
    if (kv.perdidos != null) state.perdidos = +kv.perdidos;
    updated = true;
  } else if (line.startsWith('[CHAN-ERR] ')) {
    const kv = parseKV(line.slice(11));
    Object.keys(state.errMap).forEach(k => { if (kv[k] != null) state.errMap[k] = +kv[k]; });
    updated = true;
  } else if (line.startsWith('[LINK] ')) {
    const parts = line.slice(7).trim().split(/\s+/);
    const key = (parts[0] || '').toUpperCase();
    if (key.includes('>')) {
      const kv = parseKV(line.slice(7));
      const lk = getLink(key);
      ['data','retx','copias','ack','ack_perdido','sin_ack','pendiente','bytes','lat_ack_ms'].forEach(k => {
        if (kv[k] != null) lk[k] = +kv[k];
      });
      updated = true;
    }
  }

  if (updated) {
    renderAll();
  }
}

function computeDerived() {
  const spanMs = state.hasChanSummary && state.ventanaMs > 0
    ? state.ventanaMs
    : (state.tFirstMs > 0 ? Math.max(1400, state.tLastMs - state.tFirstMs + 1400) : 0);
  const durS = spanMs / 1000;

  const occPct = state.hasChanSummary
    ? state.ocupadoPct
    : (spanMs > 0 ? Math.min(100, state.durBusyMs * 100 / spanMs) : 0);
  const selfPct = state.hasChanSummary
    ? state.propioPct
    : (spanMs > 0 ? Math.min(100, state.durSelfMs * 100 / spanMs) : 0);

  let uniData = 0, uniRetx = 0, uniAck = 0, uniAckLost = 0, bcastData = 0, bcastCopies = 0;
  let totBytes = 0, latWeighted = 0, latAckCnt = 0;
  const txUniByNode = { '1': 0, '2': 0, '3': 0 };
  const txBcastByNode = { '1': 0, '2': 0, '3': 0 };

  Object.values(state.links).forEach(lk => {
    const [src, dst] = lk.key.split('>');
    totBytes += lk.bytes;
    if (dst === 'F') {
      bcastData += lk.data;
      bcastCopies += lk.copias;
      if (src in txBcastByNode) txBcastByNode[src] += lk.data;
    } else {
      uniData += lk.data;
      uniRetx += lk.retx;
      uniAck += lk.ack;
      uniAckLost += lk.ack_perdido;
      if (lk.lat_ack_ms > 0 && lk.ack > 0) {
        latWeighted += lk.lat_ack_ms * lk.ack;
        latAckCnt += lk.ack;
      }
      if (src in txUniByNode) txUniByNode[src] += lk.ack;
    }
  });

  const uniAttempts = uniData + uniRetx;
  const prt = uniAttempts > 0 ? Math.min(100, (uniAck * 100) / uniAttempts) : 100;
  const retPerFrame = uniAck > 0 ? (uniRetx / uniAck) : 0;
  const ackLossPct = uniAck > 0 ? Math.min(100, (uniAckLost * 100) / uniAck) : 0;
  const latAckMs = latAckCnt > 0 ? Math.round(latWeighted / latAckCnt) : 0;

  const validFrames = state.rx + state.tx;
  const per = (validFrames + state.errores) > 0
    ? Math.min(100, (state.errores * 100) / (validFrames + state.errores)) : 0;

  // Equidad de Jain: sobre emisores unicast activos (para que un GO broadcast de testigo C no sesgue J)
  const uniXs = Object.values(txUniByNode).filter(v => v > 0);
  const xs = uniXs.length > 0 ? uniXs : Object.values(txBcastByNode).filter(v => v > 0);
  let jain = 1.0;
  if (xs.length > 0) {
    const sum = xs.reduce((a, b) => a + b, 0);
    const sum2 = xs.reduce((a, b) => a + b * b, 0);
    jain = sum2 > 0 ? (sum * sum) / (xs.length * sum2) : 1.0;
  }

  const totalDataAttempts = uniAttempts + bcastData + bcastCopies + state.errores;
  const deliveredData = uniAck + bcastData;
  const G = durS > 0.5 ? (totalDataAttempts * T_FRAME_SEC) / durS : 0;
  const S = durS > 0.5 ? Math.min(1.0, (deliveredData * T_FRAME_SEC) / durS) : 0;
  const goodput = durS > 0.1 ? (totBytes / durS) : 0;

  return {
    durS, occPct, selfPct, prt, uniAck, uniAttempts, uniRetx, uniAckLost,
    retPerFrame, ackLossPct, latAckMs, validFrames, per, jain, G, S, goodput, totBytes
  };
}

function renderAll() {
  const m = computeDerived();

  document.getElementById('durBadge').textContent = `Ventana: ${m.durS.toFixed(1)} s`;
  document.getElementById('k_occ').textContent = m.occPct.toFixed(1) + '%';
  document.getElementById('k_occ_sub').textContent = `Propio C: ${m.selfPct.toFixed(1)}% · Ventana ${m.durS.toFixed(1)} s`;
  document.getElementById('k_prt').textContent = m.prt.toFixed(1) + '%';
  document.getElementById('k_prt_sub').textContent = `${m.uniAck} ACK / ${m.uniAttempts} intentos unicast`;
  document.getElementById('k_ret').textContent = m.retPerFrame.toFixed(2) + ' /trama';
  document.getElementById('k_ackloss_sub').textContent = `Retx: ${m.uniRetx} · ACK perdido: ${m.uniAckLost} (${m.ackLossPct.toFixed(1)}%)`;
  document.getElementById('k_err').textContent = state.errores;
  document.getElementById('k_err_sub').textContent = `Sin preámbulo: ${state.errMap.sin_preambulo} · Sueltos: ${state.sueltos}`;
  document.getElementById('k_lat').textContent = m.latAckMs + ' ms';
  document.getElementById('k_lat_sub').textContent = m.latAckMs > 0 ? 'Latencia media DATA → ACK' : 'Sin ACKs medidos aún';
  document.getElementById('k_jain').textContent = m.jain.toFixed(3);
  document.getElementById('k_mac').textContent = 'S=' + m.S.toFixed(2);
  document.getElementById('k_mac_sub').textContent = `G=${m.G.toFixed(2)} · Goodput: ${m.goodput.toFixed(2)} B/s`;
  document.getElementById('k_frm').textContent = m.validFrames;
  document.getElementById('k_frm_sub').textContent = `RX: ${state.rx} · TX(C): ${state.tx} · ${m.totBytes} B`;

  // Desglose errores
  document.getElementById('errSummaryTag').textContent = `PER estimado: ${m.per.toFixed(1)}%`;
  Object.keys(state.errMap).forEach(k => {
    const el = document.getElementById('e_' + k);
    if (el) el.textContent = state.errMap[k];
  });
  document.getElementById('e_sueltos').textContent = state.sueltos;
  document.getElementById('e_perdidos').textContent = state.perdidos;

  // Tabla [LINK]
  const linksArr = Object.values(state.links).sort((a, b) => a.key.localeCompare(b.key));
  document.getElementById('linkCountTag').textContent = linksArr.length + ' enlace(s) observado(s)';
  const lBody = document.getElementById('linkTableBody');
  if (linksArr.length === 0) {
    lBody.innerHTML = '<tr><td colspan="9" style="text-align:center;color:var(--dim);padding:18px">Esperando tramas en el canal IR...</td></tr>';
  } else {
    lBody.innerHTML = linksArr.map(lk => {
      const [s, d] = lk.key.split('>');
      const isB = d === 'F';
      const att = lk.data + lk.retx;
      const prtTxt = isB ? `${lk.copias} cop.` : (att > 0 ? ((lk.ack * 100 / att).toFixed(1) + '%') : '—');
      return `<tr>
        <td><strong>${nodeLbl(s)} &rarr; ${nodeLbl(d)}</strong></td>
        <td>${lk.data}</td>
        <td>${lk.retx > 0 ? '<span class="pill warn">'+lk.retx+'</span>' : '0'}</td>
        <td style="color:var(--ok)">${isB ? '—' : lk.ack}</td>
        <td>${lk.ack_perdido > 0 ? '<span class="pill err">'+lk.ack_perdido+'</span>' : '0'}</td>
        <td>${lk.sin_ack > 0 ? '<span class="pill err">'+lk.sin_ack+'</span>' : '0'}</td>
        <td><strong>${prtTxt}</strong></td>
        <td>${lk.bytes} B</td>
        <td>${lk.lat_ack_ms > 0 ? (lk.lat_ack_ms + ' ms') : '—'}</td>
      </tr>`;
    }).join('');
  }

  // Tabla [OBS]
  document.getElementById('obsCountTag').textContent = state.obsTotal + ' eventos';
  const oBody = document.getElementById('obsTableBody');
  if (state.obsFeed.length === 0) {
    oBody.innerHTML = '<tr><td colspan="9" style="text-align:center;color:var(--dim);padding:18px">Sin eventos [OBS] todavía.</td></tr>';
  } else {
    oBody.innerHTML = state.obsFeed.map(ev => {
      let badge = '<span class="pill info">RX</span>';
      if (ev.ev === 'TX') badge = '<span class="pill purp">TX</span>';
      else if (ev.ev === 'ERR') badge = '<span class="pill err">ERR</span>';
      else if (ev.ev === 'SUELTO') badge = '<span class="pill warn">SUELTO</span>';
      let tBadge = ev.tipo === 'ACK' ? '<span class="pill ok">ACK</span>'
                 : (ev.dst === 'F' ? '<span class="pill warn">BCAST</span>' : escHtml(ev.tipo));
      let flg = [];
      if (ev.more) flg.push('MORE');
      if (ev.dst === 'F') flg.push('c=' + ev.copia);
      const route = ev.src ? `${nodeLbl(ev.src)} &rarr; ${nodeLbl(ev.dst)}` : 'Canal IR';
      return `<tr>
        <td>${ev.t.toFixed(2)}s</td>
        <td>${badge}</td>
        <td>${route}</td>
        <td>${tBadge}</td>
        <td>${escHtml(ev.seq)}</td>
        <td>${ev.len} B</td>
        <td>${flg.join(' ') || '—'}</td>
        <td style="color:var(--dim)">${escHtml(ev.nota)}</td>
        <td>${escHtml(ev.durLat)}</td>
      </tr>`;
    }).join('');
  }

  // Series temporales (solo agrega punto cuando cambia la actividad)
  const sig = `${state.rx}|${state.tx}|${state.errores}|${m.uniRetx}|${m.uniAck}|${state.sueltos}`;
  if ((m.validFrames > 0 || state.errores > 0) && sig !== state.lastSig) {
    state.lastSig = sig;
    const tSec = +((state.tLastMs || 0) / 1000).toFixed(1);
    tsData.t.push(tSec);
    tsData.prt.push(m.prt);
    tsData.occ.push(m.occPct);
    tsData.per.push(m.per);
    tsData.valid.push(m.validFrames);
    tsData.retx.push(m.uniRetx);
    tsData.err.push(state.errores);
    tsData.lat.push(m.latAckMs);
    tsData.ackLoss.push(m.ackLossPct);
    tsData.G.push(m.G);
    tsData.S.push(m.S);
    if (tsData.t.length > MAX_PTS) Object.keys(tsData).forEach(k => tsData[k].shift());
  }

  drawCharts();
}

function drawTimeChart(canvasId, seriesList, yMin, yMax, unit, y2Min, y2Max, unit2) {
  const c = document.getElementById(canvasId);
  if (!c) return;
  const ctx = c.getContext('2d');
  const W = c.width, H = c.height;
  ctx.clearRect(0, 0, W, H);

  const hasR = y2Max != null;
  const padL = 46, padR = hasR ? 42 : 14, padT = 14, padB = 22;
  const pw = W - padL - padR, ph = H - padT - padB;

  ctx.strokeStyle = '#21262d'; ctx.lineWidth = 1;
  ctx.fillStyle = '#8b949e'; ctx.font = '10px system-ui, sans-serif';
  for (let i = 0; i <= 4; i++) {
    const y = padT + (ph * i / 4);
    const val = yMax - ((yMax - yMin) * i / 4);
    ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(W - padR, y); ctx.stroke();
    ctx.fillText(val.toFixed(yMax <= 5 ? 1 : 0) + unit, 4, y + 3);
    if (hasR) {
      const val2 = y2Max - ((y2Max - y2Min) * i / 4);
      ctx.fillText(val2.toFixed(0) + (unit2 || ''), W - padR + 4, y + 3);
    }
  }

  const N = tsData.t.length;
  if (N === 0) {
    ctx.fillStyle = '#8b949e';
    ctx.fillText('Esperando eventos [OBS] / [CHAN] para graficar...', padL + 25, padT + ph / 2);
    return;
  }

  ctx.fillText(tsData.t[0].toFixed(0) + 's', padL, H - 5);
  if (N > 1) ctx.fillText(tsData.t[N - 1].toFixed(0) + 's', W - padR - 26, H - 5);

  seriesList.forEach(s => {
    const arr = s.data, mn = s.right ? y2Min : yMin, mx = s.right ? y2Max : yMax;
    ctx.strokeStyle = s.color; ctx.lineWidth = 2; ctx.beginPath();
    for (let i = 0; i < N; i++) {
      const x = N === 1 ? (padL + pw / 2) : (padL + (pw * i / (N - 1)));
      const v = Math.min(mx, Math.max(mn, arr[i]));
      const y = padT + ph - ((v - mn) / (mx - mn || 1)) * ph;
      if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
    }
    ctx.stroke();
    const lx = N === 1 ? (padL + pw / 2) : (padL + pw);
    const lv = Math.min(mx, Math.max(mn, arr[N - 1]));
    const ly = padT + ph - ((lv - mn) / (mx - mn || 1)) * ph;
    ctx.fillStyle = s.color; ctx.beginPath(); ctx.arc(lx, ly, 3.5, 0, Math.PI * 2); ctx.fill();
  });
}

function drawMacCurve() {
  const c = document.getElementById('chartMac');
  if (!c) return;
  const ctx = c.getContext('2d');
  const W = c.width, H = c.height;
  ctx.clearRect(0, 0, W, H);
  const padL = 44, padR = 14, padT = 14, padB = 22;
  const pw = W - padL - padR, ph = H - padT - padB;
  const gMax = 3.0, sMax = 0.8;

  ctx.strokeStyle = '#21262d'; ctx.lineWidth = 1;
  ctx.fillStyle = '#8b949e'; ctx.font = '10px system-ui, sans-serif';
  for (let i = 0; i <= 4; i++) {
    const y = padT + (ph * i / 4);
    ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(W - padR, y); ctx.stroke();
    ctx.fillText('S=' + (sMax * (1 - i / 4)).toFixed(2), 4, y + 3);
  }
  ctx.fillText('G=0', padL, H - 5);
  ctx.fillText('G=1.5', padL + pw / 2 - 12, H - 5);
  ctx.fillText('G=3.0', W - padR - 28, H - 5);

  const models = [
    { color: '#8b949e', fn: g => g * Math.exp(-2 * g) },
    { color: '#d29922', fn: g => g * Math.exp(-g) },
    { color: '#bc8cff', fn: g => { const q = Math.min(1, g / 3); return 3 * q * (1 - q) * (1 - q); } },
    { color: '#3fb950', fn: g => { const a = 0.12; return (g * Math.exp(-a * g)) / (g * (1 + 2 * a) + Math.exp(-a * g)); } }
  ];
  models.forEach(m => {
    ctx.strokeStyle = m.color; ctx.lineWidth = 1.5; ctx.setLineDash([4, 3]); ctx.beginPath();
    for (let k = 0; k <= 60; k++) {
      const g = (gMax * k) / 60, s = Math.min(sMax, m.fn(g));
      const x = padL + (g / gMax) * pw, y = padT + ph - (s / sMax) * ph;
      if (k === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
    }
    ctx.stroke();
  });
  ctx.setLineDash([]);
  ctx.fillStyle = '#58a6ff';
  for (let i = 0; i < tsData.G.length; i++) {
    const x = padL + (Math.min(gMax, tsData.G[i]) / gMax) * pw;
    const y = padT + ph - (Math.min(sMax, tsData.S[i]) / sMax) * ph;
    ctx.beginPath(); ctx.arc(x, y, i === tsData.G.length - 1 ? 5 : 3, 0, Math.PI * 2); ctx.fill();
  }
}

function drawCharts() {
  drawTimeChart('chartPdr', [
    { data: tsData.prt, color: '#3fb950' },
    { data: tsData.occ, color: '#39c5cf' },
    { data: tsData.per, color: '#f85149' }
  ], 0, 100, '%');

  const maxTr = Math.max(5, ...tsData.valid, ...tsData.retx, ...tsData.err);
  drawTimeChart('chartTraffic', [
    { data: tsData.valid, color: '#58a6ff' },
    { data: tsData.retx, color: '#d29922' },
    { data: tsData.err, color: '#f85149' }
  ], 0, Math.ceil(maxTr * 1.15), '');

  const maxLat = Math.max(1000, ...tsData.lat);
  drawTimeChart('chartLat', [
    { data: tsData.lat, color: '#d29922', right: false },
    { data: tsData.ackLoss, color: '#f85149', right: true }
  ], 0, Math.ceil(maxLat / 200) * 200, '', 0, 100, '%');

  drawMacCurve();
}

function buildCsvRow() {
  const m = computeDerived();
  const now = new Date();
  const fecha = now.toISOString().slice(0, 10);
  const hora = now.toTimeString().slice(0, 8);
  return `${fecha},${hora},${m.durS.toFixed(1)},${m.occPct.toFixed(1)},${m.selfPct.toFixed(1)},${m.prt.toFixed(1)},${m.per.toFixed(1)},${m.retPerFrame.toFixed(2)},${m.ackLossPct.toFixed(1)},${m.latAckMs},${m.jain.toFixed(3)},${m.G.toFixed(3)},${m.S.toFixed(3)},${m.goodput.toFixed(2)},${state.rx},${state.tx},${state.errores},${state.errMap.sin_preambulo},${state.errMap.checksum},${state.sueltos},${m.totBytes}`;
}

function saveSnapshot() {
  savedRuns.push(buildCsvRow());
  document.getElementById('savedCnt').textContent = savedRuns.length;
}

function exportCSV() {
  const now = new Date();
  const fecha = now.toISOString().slice(0, 10);
  const hora = now.toTimeString().slice(0, 8);
  const hdr = 'fecha,hora,ventana_s,ocupado_pct,propio_pct,p_rt_pct,PER_pct,reintentos_trama,perdida_ACK_pct,lat_ack_ms,equidad_Jain,G,S,goodput_Bps,rx_validas,tx_C,errores_tot,colisiones_sin_preambulo,err_checksum,sueltos_ruido,bytes_observados\n';
  const rows = savedRuns.length > 0 ? savedRuns.join('\n') : buildCsvRow();
  const blob = new Blob([hdr + rows + '\n'], { type: 'text/csv;charset=utf-8;' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = `monitor_canal_irethernet_${fecha}_${hora.replace(/:/g,'')}.csv`;
  a.click();
}

function connectWS() {
  if (!location.hostname || location.protocol === 'file:') {
    sttEl.textContent = 'modo offline (preview)';
    return;
  }
  ws = new WebSocket('ws://' + location.hostname + ':81/');
  ws.onopen = () => { dotEl.className = 'on'; sttEl.textContent = 'en vivo'; };
  ws.onclose = () => {
    dotEl.className = ''; sttEl.textContent = 'desconectado, reintentando...';
    setTimeout(connectWS, 2000);
  };
  ws.onmessage = e => {
    const i = e.data.indexOf(' ');
    if (i > 0) processLine(+e.data.slice(0, i), e.data.slice(i + 1));
    else processLine(0, e.data);
  };
}

renderAll();
connectWS();
</script>
</body>
</html>
)HTML";

static WebServer        http(80);
static WebSocketsServer ws(81);
static uint32_t         wsNext = 0;   ///< próxima línea del registro a enviar

/** Registro desde la tarea web: va al UART y al ring buffer, sin pasar por Log. */
void webLog(const char* fmt, ...) {
    char buf[LOG_LINE_MAX + 2];  // + "\r\n"
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(buf, LOG_LINE_MAX, fmt, ap);
    va_end(ap);
    if (len < 0) return;
    if (len >= LOG_LINE_MAX) len = LOG_LINE_MAX - 1;
    logPush(millis(), buf, len);

    // En el UART, no meterse en medio de una línea de la tarea IR (pasaba al arrancar, en
    // pleno menú). Espera la tarea web, con tope: la tarea IR nunca espera a la web.
    for (uint8_t i = 0; i < 50 && Log.midLine(); i++) vTaskDelay(pdMS_TO_TICKS(2));
    buf[len]     = '\r';
    buf[len + 1] = '\n';
    Serial0.write((const uint8_t*)buf, len + 2);  // una sola escritura: no se intercala
}

/** Formatea una línea del registro para el navegador: "<ms> <texto>". */
int formatLine(const LogLine& l, char* out, size_t size) {
    return snprintf(out, size, "%lu %s", (unsigned long)l.ms, l.text);
}

void onWsEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
    if (type == WStype_CONNECTED) {
        IPAddress ip = ws.remoteIP(num);
        webLog("[WEB] Cliente %u conectado desde %s", num, ip.toString().c_str());
        // Lo que ya está en el ring buffer, hasta donde llegó el envío en vivo
        uint32_t total = logTotal();
        uint32_t first = total > LOG_LINES ? total - LOG_LINES : 0;
        LogLine l;
        char out[LOG_LINE_MAX + 12];
        for (uint32_t i = first; i < wsNext; i++) {
            if (!logGet(i, l)) continue;
            int len = formatLine(l, out, sizeof(out));
            ws.sendTXT(num, out, len);
        }
    } else if (type == WStype_DISCONNECTED) {
        webLog("[WEB] Cliente %u desconectado", num);
    }
}

/** Envía a los navegadores las líneas nuevas del registro (un tope por vuelta). */
void pumpLog() {
    uint32_t total = logTotal();
    if (ws.connectedClients() == 0) {
        wsNext = total;  // sin clientes no se acumula nada: al conectar reciben el ring buffer
        return;
    }
    if (total - wsNext > LOG_LINES) {
        uint32_t lost = total - wsNext - LOG_LINES;
        wsNext = total - LOG_LINES;
        char msg[64];
        int len = snprintf(msg, sizeof(msg), "%lu [WEB] … %lu líneas perdidas (la web se atrasó)",
                           (unsigned long)millis(), (unsigned long)lost);
        ws.broadcastTXT(msg, len);
    }
    LogLine l;
    char out[LOG_LINE_MAX + 12];
    for (uint8_t sent = 0; sent < 20 && wsNext < total; sent++, wsNext++) {
        if (!logGet(wsNext, l)) continue;
        int len = formatLine(l, out, sizeof(out));
        ws.broadcastTXT(out, len);
    }
}

void webTask(void*) {
    webLog("[WEB] Encendiendo WiFi...");
    Serial0.flush();  // que la línea salga completa si la tensión cae al encender la radio
    // Dispositivos que entran y salen del AP (para saber en qué condición corre cada prueba)
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) {
        webLog("[WEB] Dispositivo conectado al AP (%u en total)", WiFi.softAPgetStationNum());
    }, ARDUINO_EVENT_WIFI_AP_STACONNECTED);
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) {
        webLog("[WEB] Dispositivo desconectado del AP (%u en total)", WiFi.softAPgetStationNum());
    }, ARDUINO_EVENT_WIFI_AP_STADISCONNECTED);
    WiFi.mode(WIFI_AP);
    WiFi.setTxPower(WIFI_TX_POWER);
    WiFi.softAP(WIFI_SSID, WIFI_PASS, WIFI_CHANNEL, 0, WIFI_MAX_STA);
    WiFi.setTxPower(WIFI_TX_POWER);  // softAP() puede volver a la potencia por defecto
    webLog("[WEB] AP \"%s\" listo en http://%s (core %d)",
           WIFI_SSID, WiFi.softAPIP().toString().c_str(), xPortGetCoreID());

    http.on("/", []() { http.send_P(200, "text/html; charset=utf-8", INDEX_HTML); });
    http.onNotFound([]() { http.send(404, "text/plain", "no encontrado"); });
    http.begin();
    ws.onEvent(onWsEvent);
    ws.enableHeartbeat(15000, 3000, 2);  // corta a los clientes que desaparecen sin cerrar (~20 s)
    ws.begin();

    for (;;) {
        http.handleClient();
        ws.loop();
        pumpLog();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

#endif  // WIFI_ENABLED

// ============================================================
// Setup
// ============================================================

void setup() {
    Serial.begin(115200);
    delay(500);

    Serial.println(F("===================================="));
    Serial.println(F("  IREthernet — Nodo 0x3 (ESP32)     "));
    Serial.println(F("===================================="));

    IREthernetLogOut = &Log;  // el log de la librería también va al registro web
    obsReset();
    IREthernet.setObserver(obsCallback);
    SETUP_SIMULATED_POWER();
    IREthernet.begin(MY_ADDR, IR_SEND_PIN, IR_RECV_PIN);

    Serial.print(F("[SYS] Tarea IR en core "));
    Serial.println(xPortGetCoreID());
#if WIFI_ENABLED
    if (esp_reset_reason() == ESP_RST_BROWNOUT) {
        // Sin esto la placa queda en un bucle de reinicios: arranca, enciende el WiFi y se cae
        Serial.println(F("[SYS] ⚠️ El reinicio anterior fue por brownout (caída de tensión al encender el WiFi)."));
        Serial.println(F("[SYS] WiFi deshabilitado en este arranque; el nodo IR funciona igual. RESET para reintentar."));
    } else {
        xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 1, nullptr, 0);
    }
#else
    Serial.println(F("[SYS] WiFi deshabilitado (WIFI_ENABLED 0)"));
#endif

    printMenu();
}

// ============================================================
// Loop
// ============================================================

void loop() {
    // --- Recibir frames ---
    IRFrame frame;
    if (IREthernet.receive(frame)) {
        if (frame.type == IRETH_TYPE_DATA) {
            handleFrame(frame);
        }
    }
    checkReasmTimeouts();
    obsDrain();
    obsPeriodicSummary();

    // --- Corrida armada: arrancar en el instante acordado por el GO ---
    if (runPending && (long)(millis() - runStartMs) >= 0) {
        runPending = runArmed = false;
        runTest(runDst, runN, true);
    }

    // --- Lectura de comandos por Serial ---
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\n' || c == '\r') {
            serialLineBuf.trim();
            if (serialLineBuf.length() > 0) {
                processCommand(serialLineBuf);
                serialLineBuf = "";
            }
        } else if (c == '\b' || (uint8_t)c == 0x7F) {
            // Manejar tecla Backspace / Delete
            if (serialLineBuf.length() > 0) {
                serialLineBuf.remove(serialLineBuf.length() - 1);
            }
        } else {
            serialLineBuf += c;
        }
    }
}
