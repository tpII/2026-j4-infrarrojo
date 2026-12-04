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
<html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>IREthernet C</title>
<style>
:root{--bg:#111418;--panel:#1a1f25;--fg:#d6dde4;--dim:#7d8894;--ok:#5cc87a;--warn:#e0b44c;--err:#e8655a;--ir:#7fb0e8}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--fg);font:14px/1.4 system-ui,sans-serif;display:flex;flex-direction:column;height:100vh}
header{display:flex;align-items:center;gap:12px;padding:8px 16px;background:var(--panel);flex-wrap:wrap}
h1{font-size:16px;margin:0;font-weight:600}
#st{display:flex;align-items:center;gap:6px;color:var(--dim)}
#dot{width:10px;height:10px;border-radius:50%;background:var(--err)}
#dot.on{background:var(--ok)}
header .sp{flex:1}
button,label{font:inherit;color:var(--fg)}
button{background:#2a323b;border:1px solid #39424c;border-radius:4px;padding:3px 10px;cursor:pointer}
#log{flex:1;overflow-y:auto;margin:0;padding:8px 16px;font:12px/1.45 ui-monospace,Consolas,monospace;white-space:pre-wrap;word-break:break-all}
#log div{display:flex;gap:10px}
#log .t{color:var(--dim);flex:none;min-width:8.5ch;text-align:right}
.ir{color:var(--ir)}.app{color:var(--fg)}.test{color:var(--warn)}.err{color:var(--err)}.web{color:var(--dim)}
</style></head><body>
<header><h1>IREthernet &middot; Nodo C (0x3)</h1>
<span id="st"><span id="dot"></span><span id="stt">desconectado</span></span>
<span class="sp"></span>
<span id="cnt" style="color:var(--dim)">0 l&iacute;neas</span>
<label><input type="checkbox" id="auto" checked> scroll autom&aacute;tico</label>
<button id="clr">Limpiar</button></header>
<pre id="log"></pre>
<script>
const log=document.getElementById('log'),auto=document.getElementById('auto'),
dot=document.getElementById('dot'),stt=document.getElementById('stt'),cnt=document.getElementById('cnt');
const MAX=3000;let n=0;
function cls(s){if(/!!|⚠|ERROR|fallid|descartad/i.test(s))return'err';
if(s.startsWith('[IRETH]'))return'ir';if(s.startsWith('[TEST]'))return'test';
if(s.startsWith('[WEB]'))return'web';return'app'}
function add(ms,s){const d=document.createElement('div'),t=document.createElement('span'),x=document.createElement('span');
t.className='t';t.textContent=(ms/1000).toFixed(3);x.className=cls(s);x.textContent=s;d.append(t,x);
log.appendChild(d);n++;while(log.childElementCount>MAX)log.firstChild.remove();
cnt.textContent=n+' líneas';if(auto.checked)log.scrollTop=log.scrollHeight}
log.addEventListener('scroll',()=>{auto.checked=log.scrollTop+log.clientHeight>=log.scrollHeight-4});
document.getElementById('clr').onclick=()=>{log.textContent='';n=0;cnt.textContent='0 líneas'};
function conn(){const ws=new WebSocket('ws://'+location.hostname+':81/');
ws.onopen=()=>{dot.className='on';stt.textContent='en vivo'};
ws.onclose=()=>{dot.className='';stt.textContent='desconectado, reintentando…';setTimeout(conn,2000)};
ws.onmessage=e=>{const i=e.data.indexOf(' ');add(+e.data.slice(0,i),e.data.slice(i+1))}}
conn();
</script></body></html>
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
