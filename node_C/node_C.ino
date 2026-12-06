/**
 * node_C.ino — Nodo 0x3 (ESP32 Wemos D1 R32)
 *
 * Nodo genérico de la red IREthernet con soporte de:
 *   - CSMA/CA sobre infrarrojo
 *   - Stop-and-Wait ARQ con Deduplicación por número de secuencia
 *   - Fragmentación y reensamblado de mensajes largos (strings)
 *   - Visualización HEX y ASCII formateado
 *   - Alimentación simulada directa en pines consecutivos
<<<<<<< HEAD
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
=======
>>>>>>> catedra/main
 *
 * Conexión física sin jumpers (módulos con patas GND - VCC - OUT/DAT):
 *   Bloque EMISOR (IO26, IO25, IO17):
 *     IO26 -> GND
 *     IO25 -> VCC (OUTPUT HIGH)
 *     IO17 -> DAT (Señal TX)
 *
 *   Bloque RECEPTOR (IO16, IO27, IO14):
<<<<<<< HEAD
 *     IO16 -> OUT (Señal RX)
 *     IO27 -> VCC (OUTPUT HIGH)
 *     IO14 -> GND (OUTPUT LOW)
=======
 *     IO16 -> GND
 *     IO27 -> VCC (OUTPUT HIGH)
 *     IO14 -> OUT (Señal RX)
>>>>>>> catedra/main
 *
 * Proyecto: TdP2 2026 — IREthernet
 */

#include <IREthernet.h>

// ============================================================
<<<<<<< HEAD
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
=======
>>>>>>> catedra/main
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
<<<<<<< HEAD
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
=======
>>>>>>> catedra/main

// ============================================================
// Estado de aplicación
// ============================================================
static uint8_t txCounter = 0;          ///< contador de transmisiones simples
<<<<<<< HEAD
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
=======
static String  customMessage = "";     ///< string custom a enviar si está seteado

// Buffer de reensamblado en recepción
#define MAX_MSG_BUF 256
static char     rxMsgBuffer[MAX_MSG_BUF];
static uint16_t rxMsgLen = 0;
>>>>>>> catedra/main

// Buffer de lectura por Serial
static String   serialLineBuf = "";

<<<<<<< HEAD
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

=======
>>>>>>> catedra/main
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
<<<<<<< HEAD
    Serial.println(F("  T <d> <n> → prueba: n mensajes a d (1/2/3/B), X aborta"));
    Serial.println(F("  P <d> <n> → armar prueba (arranca con un GO), X desarma"));
    Serial.println(F("  G [s]   → GO: arranque coordinado en s seg (3-60, def 3)"));
    Serial.println(F("  O [0|1] → resumen del canal / apagar o prender líneas [OBS]"));
    Serial.println(F("  S       → estadísticas"));
    Serial.println(F("  R       → resetear estadísticas"));
=======
>>>>>>> catedra/main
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
<<<<<<< HEAD
 * (2 bytes de control APP_FRAG + MSG_ID/FRAG_IDX + hasta 6 bytes de texto por trama).
=======
 * (1 byte de control APP_FRAG + hasta 7 bytes de texto por trama).
>>>>>>> catedra/main
 */
bool sendStringFragmented(uint8_t dst, const String& text) {
    uint8_t totalLen = text.length();
    uint8_t offset = 0;
    uint8_t fragIndex = 0;
<<<<<<< HEAD
    uint8_t msgId = txMsgId++ & 0x0F;

    Serial.print(F("[APP-TX] Iniciando envío de string ("));
    Serial.print(totalLen);
    Serial.print(F(" bytes, msg="));
    Serial.print(msgId);
    Serial.print(F(") a dst=0x"));
=======

    Serial.print(F("[APP-TX] Iniciando envío de string ("));
    Serial.print(totalLen);
    Serial.print(F(" bytes) a dst=0x"));
>>>>>>> catedra/main
    Serial.println(dst, HEX);

    while (offset < totalLen) {
        uint8_t chunk = totalLen - offset;
<<<<<<< HEAD
        if (chunk > APP_FRAG_TEXT_MAX) chunk = APP_FRAG_TEXT_MAX;

        bool isLast = (offset + chunk >= totalLen);
        uint8_t payload[IRETH_MAX_PAYLOAD];
        payload[0] = isLast ? APP_FRAG_END : APP_FRAG_CONT;
        payload[1] = (uint8_t)((msgId << 4) | (fragIndex & 0x0F));

        for (uint8_t i = 0; i < chunk; i++) {
            payload[APP_FRAG_HDR + i] = (uint8_t)text.charAt(offset + i);
=======
        if (chunk > 7) chunk = 7; // máx 7 bytes útiles por trama de 8 bytes

        bool isLast = (offset + chunk >= totalLen);
        uint8_t payload[8];
        payload[0] = isLast ? APP_FRAG_END : APP_FRAG_CONT;

        for (uint8_t i = 0; i < chunk; i++) {
            payload[1 + i] = (uint8_t)text.charAt(offset + i);
>>>>>>> catedra/main
        }

        Serial.print(F("[APP-TX] Fragmento "));
        Serial.print(fragIndex);
        Serial.print(F(" ("));
        Serial.print(chunk);
        Serial.print(F(" bytes) ["));
        Serial.print(isLast ? F("END") : F("CONT"));
        Serial.print(F("]: \""));
        for (uint8_t i = 0; i < chunk; i++) {
<<<<<<< HEAD
            Serial.print((char)payload[APP_FRAG_HDR + i]);
        }
        Serial.println(F("\""));

        bool ok = IREthernet.send(dst, payload, APP_FRAG_HDR + chunk, !isLast);
=======
            Serial.print((char)payload[1 + i]);
        }
        Serial.println(F("\""));

        bool ok = IREthernet.send(dst, payload, 1 + chunk);
>>>>>>> catedra/main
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

<<<<<<< HEAD
    if (dst == IRETH_ADDR_BROADCAST) {
        Serial.println(F("[APP-TX] ✅ String completo enviado (broadcast, sin confirmación)"));
    } else {
        Serial.println(F("[APP-TX] ✅ String completo enviado y confirmado!"));
    }
=======
    Serial.println(F("[APP-TX] ✅ String completo enviado y confirmado!"));
>>>>>>> catedra/main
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
<<<<<<< HEAD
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
=======
>>>>>>> catedra/main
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
<<<<<<< HEAD
        handleFragment(frame);
=======
        uint8_t textBytes = frame.len - 1;
        for (uint8_t i = 0; i < textBytes; i++) {
            if (rxMsgLen < MAX_MSG_BUF - 1) {
                rxMsgBuffer[rxMsgLen++] = (char)frame.payload[1 + i];
            }
        }

        if (type == APP_FRAG_END) {
            rxMsgBuffer[rxMsgLen] = '\0'; // terminador nulo

            Serial.println(F("---------------------------------------------"));
            Serial.print(F("📩 [MENSAJE REENSAMBLADO] De nodo 0x"));
            Serial.print(frame.src, HEX);
            Serial.print(F(" ("));
            Serial.print(rxMsgLen);
            Serial.println(F(" bytes):"));
            
            Serial.print(F("   HEX:   "));
            for (uint8_t i = 0; i < rxMsgLen; i++) {
                if ((uint8_t)rxMsgBuffer[i] < 0x10) Serial.print('0');
                Serial.print((uint8_t)rxMsgBuffer[i], HEX);
                Serial.print(' ');
            }
            Serial.println();

            Serial.print(F("   ASCII: \""));
            Serial.print(rxMsgBuffer);
            Serial.println(F("\""));
            Serial.println(F("---------------------------------------------"));

            rxMsgLen = 0; // reset buffer
        } else {
            Serial.print(F("   [Fragmento parcial acumulado: "));
            Serial.print(rxMsgLen);
            Serial.println(F(" bytes]"));
        }
>>>>>>> catedra/main
        return;
    }

    // Ping / Pong / Contador simple
    if (type == APP_PING) {
        handlePing(frame.src);
    } else if (type == APP_DATA) {
<<<<<<< HEAD
        appDataRx++;
        Serial.print(F("   [Dato simple] Contador: "));
        if (frame.len > 1) Serial.println(frame.payload[1]);
        else Serial.println(F("N/A"));
    } else if (type == APP_GO && frame.dst == IRETH_ADDR_BROADCAST) {
        handleGo(frame);
=======
        Serial.print(F("   [Dato simple] Contador: "));
        if (frame.len > 1) Serial.println(frame.payload[1]);
        else Serial.println(F("N/A"));
>>>>>>> catedra/main
    }
}

// ============================================================
// Procesamiento de comandos serie
// ============================================================

<<<<<<< HEAD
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

=======
>>>>>>> catedra/main
void processCommand(const String& cmd) {
    if (cmd.length() == 0) return;

    char firstChar = cmd.charAt(0);

    if (firstChar == 'M' || firstChar == 'm') {
        if (cmd.length() > 2 && cmd.charAt(1) == ' ') {
            customMessage = cmd.substring(2);
        } else if (cmd.length() > 1) {
            customMessage = cmd.substring(1);
        }
<<<<<<< HEAD
        if (customMessage.length() > MAX_MSG_LEN) {
            customMessage.remove(MAX_MSG_LEN);
            Serial.print(F("[APP] Mensaje truncado al máximo de "));
            Serial.print(MAX_MSG_LEN);
            Serial.println(F(" bytes"));
        }
=======
>>>>>>> catedra/main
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

<<<<<<< HEAD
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

=======
>>>>>>> catedra/main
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
<<<<<<< HEAD
// Terminal web (core 0)
// ============================================================
#if WIFI_ENABLED

static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="es">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>IREthernet · Monitor del canal (nodo C)</title>
<style>
/* Paleta: neutros para todo lo que no es un error; los colores de estado (error,
   advertencia, OK) quedan reservados para eso. Series de los gráficos: paleta
   categórica validada para daltonismo, en orden fijo. Claro u oscuro según el sistema. */
:root{
  color-scheme:light dark;
  --page:#f6f6f6;--surface:#ffffff;--raised:#f2f2f2;--code:#fafafa;
  --ink:#191919;--ink-2:#5f5f5f;--ink-3:#8a8a8a;
  --line:rgba(11,11,11,.10);--grid:#e7e7e7;--axis:#c2c2c2;
  --accent:#257de0;--accent-ink:#1b64be;--accent-wash:rgba(37,125,224,.09);
  --s1:#257de0;--s2:#f47230;--s3:#00b894;--s4:#f2a600;
  --ok:#0aac23;--ok-ink:#006c10;
  --warn:#fbb315;--warn-ink:#875a00;--warn-wash:rgba(251,179,21,.16);
  --crit:#dc3c3d;--crit-ink:#b42324;--crit-wash:rgba(220,60,61,.10);
}
@media (prefers-color-scheme:dark){:root{
  --page:#0b0b0b;--surface:#191919;--raised:#222222;--code:#121212;
  --ink:#efefef;--ink-2:#9c9c9c;--ink-3:#747474;
  --line:rgba(255,255,255,.10);--grid:#2c2c2c;--axis:#474747;
  --accent:#338ced;--accent-ink:#84b9f3;--accent-wash:rgba(51,140,237,.13);
  --s1:#338ced;--s2:#e76624;--s3:#00a888;--s4:#d28e05;
  --ok:#0aac23;--ok-ink:#53c556;
  --warn:#fbb315;--warn-ink:#fbb315;--warn-wash:rgba(251,179,21,.12);
  --crit:#dc3c3d;--crit-ink:#ff7b7b;--crit-wash:rgba(220,60,61,.16);
}}
*{box-sizing:border-box}
body{margin:0;background:var(--page);color:var(--ink);font:13px/1.45 system-ui,-apple-system,"Segoe UI",sans-serif}
header{display:flex;align-items:center;gap:8px 10px;padding:10px 14px;background:var(--surface);border-bottom:1px solid var(--line);flex-wrap:wrap;position:sticky;top:0;z-index:10}
h1{font-size:15px;margin:0;font-weight:650}
.badge{display:inline-flex;align-items:center;gap:6px;padding:2px 9px;border-radius:999px;font-size:12px;color:var(--ink-2);border:1px solid var(--line)}
#dot{width:8px;height:8px;border-radius:50%;background:var(--ink-3)}
#dot.on{background:var(--ok)}
#dot.lost{background:var(--warn)}
.sp{flex:1}
button{font:inherit;color:var(--ink);background:var(--surface);border:1px solid var(--line);border-radius:6px;padding:5px 10px;cursor:pointer}
button:hover{background:var(--raised)}
button.pri{background:var(--accent);border-color:var(--accent);color:#fff;font-weight:600}
button.pri:hover{filter:brightness(1.08)}
.container{max-width:1460px;margin:0 auto;padding:12px;display:flex;flex-direction:column;gap:12px}
.note{color:var(--ink-2);font-size:12px;margin:0}
.grid-kpi{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(165px,100%),1fr));gap:8px}
.kpi{background:var(--surface);border:1px solid var(--line);border-radius:8px;padding:9px 12px;display:flex;flex-direction:column;gap:2px}
.kpi .lbl{color:var(--ink-2);font-size:11.5px}
.kpi .val{font-size:21px;font-weight:650}
.kpi .sub{font-size:11px;color:var(--ink-3)}
.kpi.is-err{border-color:var(--crit);box-shadow:inset 3px 0 0 var(--crit);background:var(--crit-wash)}
.kpi.is-err .val{color:var(--crit-ink)}
.kpi.is-warn{box-shadow:inset 3px 0 0 var(--warn)}
.grid-2{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(440px,100%),1fr));gap:12px}
.grid-charts{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(560px,100%),1fr));gap:12px}
.box{background:var(--surface);border:1px solid var(--line);border-radius:8px;padding:12px;display:flex;flex-direction:column;gap:9px;min-width:0}
.box-h{display:flex;align-items:baseline;justify-content:space-between;gap:8px;flex-wrap:wrap}
.box-h h2{font-size:13.5px;margin:0;font-weight:650}
.tag{font-size:11.5px;color:var(--ink-3)}
table{width:100%;border-collapse:collapse;font-size:12px}
th,td{padding:5px 8px;text-align:left;border-bottom:1px solid var(--line);font-variant-numeric:tabular-nums;white-space:nowrap}
th{color:var(--ink-2);font-weight:600;background:var(--surface);position:sticky;top:0}
.tbl-wrap{max-height:240px;overflow:auto;border:1px solid var(--line);border-radius:6px}
.pill{display:inline-block;padding:0 7px;border-radius:999px;font-size:11px;font-weight:600;border:1px solid var(--line);color:var(--ink-2)}
.pill.err{background:var(--crit);border-color:var(--crit);color:#fff}
.pill.warn{background:var(--warn-wash);border-color:transparent;color:var(--warn-ink)}
.pill.tx{background:var(--accent-wash);border-color:transparent;color:var(--accent-ink)}
td.n-err{color:var(--crit-ink);font-weight:650}
td.n-warn{color:var(--warn-ink);font-weight:600}
tr.row-err td{background:var(--crit-wash)}
.err-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(130px,100%),1fr));gap:6px}
.chip{border:1px solid var(--line);border-radius:6px;padding:5px 8px;display:flex;justify-content:space-between;align-items:center;font-size:11.5px;color:var(--ink-2)}
.chip strong{font-size:14px;color:var(--ink-3);font-variant-numeric:tabular-nums}
.chip.on{border-color:var(--crit);background:var(--crit-wash);color:var(--ink)}
.chip.on strong{color:var(--crit-ink)}
.chip.mild.on{border-color:var(--line);background:var(--warn-wash)}
.chip.mild.on strong{color:var(--warn-ink)}
.legend{display:flex;gap:4px 12px;font-size:11.5px;color:var(--ink-2);flex-wrap:wrap}
.legend span{display:inline-flex;align-items:center;gap:5px}
.legend i{width:12px;height:3px;border-radius:2px;display:inline-block}
.legend b{color:var(--ink);font-weight:600;font-variant-numeric:tabular-nums}
.chart{position:relative}
canvas{display:block;width:100%;height:210px}
.tip{position:absolute;pointer-events:none;background:var(--surface);border:1px solid var(--line);border-radius:6px;padding:5px 8px;font-size:11.5px;box-shadow:0 2px 10px rgba(0,0,0,.18);display:none;white-space:nowrap;z-index:2}
.tip i{width:9px;height:3px;display:inline-block;border-radius:2px;margin-right:5px;vertical-align:middle}
#log{height:230px;overflow:auto;margin:0;padding:8px 10px;background:var(--code);border:1px solid var(--line);border-radius:6px;font:11.5px/1.45 ui-monospace,Consolas,monospace;white-space:pre-wrap;word-break:break-all}
#log div{display:flex;gap:8px;padding-left:4px}
#log .t{color:var(--ink-3);min-width:7.5ch;text-align:right;flex:none}
#log .l-ir,#log .l-web{color:var(--ink-3)}
#log .l-obs,#log .l-app{color:var(--ink)}
#log .l-test{color:var(--accent-ink)}
#log .l-warn{color:var(--warn-ink)}
#log div.e{background:var(--crit-wash);box-shadow:inset 2px 0 0 var(--crit)}
#log .l-err{color:var(--crit-ink);font-weight:600}
label.chk{font-size:11.5px;color:var(--ink-2);display:inline-flex;align-items:center;gap:4px}
</style>
</head>
<body>
<header>
  <h1>Monitor del canal IR · nodo C</h1>
  <span class="badge"><span id="dot"></span><span id="stt">desconectado</span></span>
  <span class="badge" id="winBadge">ventana 0,0 s</span>
  <span class="sp"></span>
  <button id="btnDemo" hidden onclick="toggleDemo()">Reproducir demo</button>
  <button onclick="clearView()" title="Limpia solo esta vista; no toca los contadores del nodo">Limpiar vista</button>
  <button onclick="saveSnapshot()" title="Guarda una fila con las métricas actuales para el CSV">Guardar corrida (<span id="savedCnt">0</span>)</button>
  <button class="pri" onclick="exportCSV()">Exportar CSV</button>
</header>

<div class="container">
  <p class="note" id="scopeNote">Todo lo que muestra esta página es el canal <strong>visto desde C</strong>: C solo cuenta lo que le llega y no puede atribuir a un enlace los intentos que chocaron. Para el informe valen los contadores de los emisores (<code>[STATS]</code>). La ventana arranca con el último <code>R</code> de C o al abrir la página.</p>

  <div class="grid-kpi">
    <div class="kpi"><div class="lbl">Ocupación del canal</div><div class="val" id="k_occ">—</div><div class="sub" id="k_occ_sub">transmitiendo C: —</div></div>
    <div class="kpi" id="kc_prt"><div class="lbl">Éxito ida y vuelta (p_rt)</div><div class="val" id="k_prt">—</div><div class="sub" id="k_prt_sub">confirmados / intentos unicast</div></div>
    <div class="kpi" id="kc_ret"><div class="lbl">Reintentos por trama</div><div class="val" id="k_ret">—</div><div class="sub" id="k_ret_sub">ACK perdidos: —</div></div>
    <div class="kpi" id="kc_err"><div class="lbl">Colisiones y tramas rotas</div><div class="val" id="k_err">0</div><div class="sub" id="k_err_sub">colisiones: 0 · sueltas: 0</div></div>
    <div class="kpi"><div class="lbl">Latencia DATA → ACK</div><div class="val" id="k_lat">—</div><div class="sub">media de los enlaces unicast</div></div>
    <div class="kpi"><div class="lbl">Equidad de Jain</div><div class="val" id="k_jain">—</div><div class="sub" id="k_jain_sub">DATA nuevos por emisor</div></div>
    <div class="kpi"><div class="lbl">Throughput S / carga G</div><div class="val" id="k_mac">—</div><div class="sub" id="k_mac_sub">goodput —</div></div>
    <div class="kpi"><div class="lbl">Tramas válidas</div><div class="val" id="k_frm">0</div><div class="sub" id="k_frm_sub">escuchadas 0 · de C 0</div></div>
  </div>

  <div class="grid-2">
    <div class="box">
      <div class="box-h"><h2>Enlaces</h2><span class="tag" id="linkCountTag">sin enlaces todavía</span></div>
      <div class="tbl-wrap">
        <table>
          <thead><tr><th>Enlace</th><th>DATA</th><th>Retx</th><th>ACK</th><th>ACK perd.</th><th>Sin ACK</th><th>Éxito</th><th>Bytes</th><th>Lat. ACK</th></tr></thead>
          <tbody id="linkBody"></tbody>
        </table>
      </div>
    </div>
    <div class="box">
      <div class="box-h"><h2>Colisiones, tramas rotas y ruido</h2><span class="tag" id="perTag">tramas rotas: —</span></div>
      <div class="err-grid">
        <div class="chip" id="c_sin_preambulo"><span>colisión (sin preámbulo)</span><strong id="e_sin_preambulo">0</strong></div>
        <div class="chip" id="c_checksum"><span>checksum</span><strong id="e_checksum">0</strong></div>
        <div class="chip" id="c_hdr_timeout"><span>hdr_timeout</span><strong id="e_hdr_timeout">0</strong></div>
        <div class="chip" id="c_len_timeout"><span>len_timeout</span><strong id="e_len_timeout">0</strong></div>
        <div class="chip" id="c_len_invalido"><span>len_invalido</span><strong id="e_len_invalido">0</strong></div>
        <div class="chip" id="c_payload_timeout"><span>payload_timeout</span><strong id="e_payload_timeout">0</strong></div>
        <div class="chip" id="c_cs_timeout"><span>cs_timeout</span><strong id="e_cs_timeout">0</strong></div>
        <div class="chip" id="c_end_invalido"><span>end_invalido</span><strong id="e_end_invalido">0</strong></div>
        <div class="chip mild" id="c_sueltos"><span>señales sueltas</span><strong id="e_sueltos">0</strong></div>
        <div class="chip" id="c_perdidos"><span>eventos perdidos</span><strong id="e_perdidos">0</strong></div>
      </div>
      <p class="note"><strong>Colisión</strong>: ráfaga de paquetes sin preámbulo (dos nodos transmitiendo a la vez). <strong>Señales sueltas</strong>: controles remotos o ruido IR ajeno; no son errores del protocolo.</p>
    </div>
  </div>

  <div class="grid-charts">
    <div class="box">
      <div class="box-h"><h2>Indicadores en %</h2><span class="tag">eje: 0–100 %</span></div>
      <div class="legend" id="lg_pct"></div>
      <div class="chart"><canvas id="ch_pct"></canvas><div class="tip"></div></div>
    </div>
    <div class="box">
      <div class="box-h"><h2>Tramas acumuladas</h2><span class="tag">eje: cantidad</span></div>
      <div class="legend" id="lg_cnt"></div>
      <div class="chart"><canvas id="ch_cnt"></canvas><div class="tip"></div></div>
    </div>
    <div class="box">
      <div class="box-h"><h2>Latencia media DATA → ACK</h2><span class="tag">eje: ms</span></div>
      <div class="chart"><canvas id="ch_lat"></canvas><div class="tip"></div></div>
    </div>
    <div class="box">
      <div class="box-h"><h2>Throughput S frente a carga G</h2><span class="tag">medido (puntos) y modelos (líneas)</span></div>
      <div class="legend" id="lg_mac"></div>
      <div class="chart"><canvas id="ch_mac"></canvas><div class="tip"></div></div>
      <p class="note">G y S estimados con el tiempo de aire de las tramas que ve C: G con todos los intentos (cada colisión cuenta como dos), S solo con los que el emisor dio por buenos. Comparables con los modelos solo en corridas con payload fijo (ver metricas.md, sección 5.1).</p>
    </div>
  </div>

  <div class="grid-2">
    <div class="box">
      <div class="box-h"><h2>Eventos del observador</h2><span class="tag" id="obsCountTag">0 eventos</span></div>
      <div class="tbl-wrap">
        <table>
          <thead><tr><th>t (s)</th><th>Evento</th><th>Origen → destino</th><th>Tipo</th><th>SEQ</th><th>LEN</th><th>Flags</th><th>Nota</th><th>Duración</th></tr></thead>
          <tbody id="obsBody"></tbody>
        </table>
      </div>
    </div>
    <div class="box">
      <div class="box-h">
        <h2>Registro de C</h2>
        <div style="display:flex;gap:10px;align-items:center;flex-wrap:wrap">
          <span id="cnt" class="tag">0 líneas</span>
          <label class="chk"><input type="checkbox" id="hideDbg" checked> ocultar [DEBUG]</label>
          <label class="chk"><input type="checkbox" id="auto" checked> seguir</label>
          <button id="clrLog" style="padding:2px 8px;font-size:11.5px">Limpiar</button>
        </div>
      </div>
      <pre id="log"></pre>
    </div>
  </div>
</div>

<script>
const $ = id => document.getElementById(id);
const OFFLINE = !location.hostname || location.protocol === 'file:' || new URLSearchParams(location.search).has('demo');
const NEC_PKT_MS = 68;      // duración de un paquete NEC (IRETH_NEC_PKT_MS)
const MAX_PTS = 150, MAX_LOG = 1500, MAX_FEED = 40;
const logEl = $('log');
let ws = null, logLines = 0, savedRuns = [], renderPending = false, state, ts;

// ---------------------------------------------------------------- utilidades
const esc = s => String(s == null ? '' : s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/\x22/g,'&quot;');  // \x22: sin comillas dobles sueltas, que confunden al preprocesador de Arduino (ctags) dentro de INDEX_HTML
const css = n => getComputedStyle(document.documentElement).getPropertyValue(n).trim();
const fmt = (v, d = 1, unit = '') => v == null || !isFinite(v) ? '—' : v.toLocaleString('es-AR', {minimumFractionDigits: d, maximumFractionDigits: d}) + unit;
function parseKV(str) {
  const out = {}, re = /([A-Za-z0-9_]+)=(\S+)/g; let m;
  while ((m = re.exec(str)) !== null) out[m[1]] = m[2];
  return out;
}
function nodeLbl(h) {
  const s = String(h || '').toUpperCase();
  return {1: 'A (0x1)', 2: 'B (0x2)', 3: 'C (0x3)', F: 'broadcast'}[s] || (s ? '0x' + esc(s) : '—');
}

// ---------------------------------------------------------------- estado
// Se reconstruye solo con las líneas de texto de C (docs/interfaz_serie.md, sección 4).
// Los tiempos son millis() de C: el prefijo de cada mensaje del WebSocket y los t= de [OBS].
function initState(startMs) {
  state = {
    startMs: startMs || 0, nowMs: startMs || 0, airStartMs: startMs || 0,
    busyBase: 0, selfBase: 0, busySince: 0, selfSince: 0,  // ocupación: base del último [CHAN] + lo posterior
    rx: 0, tx: 0, errores: 0, sueltos: 0, perdidos: 0,
    errMap: {sin_preambulo: 0, checksum: 0, hdr_timeout: 0, len_timeout: 0, len_invalido: 0,
             payload_timeout: 0, cs_timeout: 0, end_invalido: 0},
    links: {}, feed: [], obsTotal: 0,
    airTry: 0,   // tiempo de aire de todos los intentos (DATA válidos, copias y colisiones)
    sig: ''
  };
  ts = {t: [], prt: [], occ: [], per: [], ackLoss: [], valid: [], retx: [], err: [], lat: [], G: [], S: []};
}
initState(0);

function link(key) {
  return state.links[key] || (state.links[key] = {key, data: 0, retx: 0, copias: 0, ack: 0, ack_perdido: 0,
    sin_ack: 0, pendiente: 0, bytes: 0, lat_ack_ms: 0, latSum: 0, latCnt: 0, durSum: 0, durN: 0});
}
function addBusy(ms, own) { state.busySince += ms; if (own) state.selfSince += ms; }
function pushFeed(ev) { state.obsTotal++; state.feed.unshift(ev); if (state.feed.length > MAX_FEED) state.feed.length = MAX_FEED; }

function processLine(ms, line) {
  addLogLine(ms, line);
  if (ms > 0) {
    if (!state.startMs) state.startMs = state.airStartMs = ms;
    if (ms > state.nowMs) state.nowMs = ms;
  }
  if (line.startsWith('[APP] Estadísticas reseteadas')) {   // R en C: ventana nueva
    initState(ms);
  } else if (line.startsWith('[OBS] ')) {
    handleObs(line.slice(6));
  } else if (line.startsWith('[CHAN] ')) {
    handleChan(parseKV(line));
    sampleSeries(true);
  } else if (line.startsWith('[CHAN-ERR] ')) {
    const kv = parseKV(line);
    for (const k in state.errMap) if (kv[k] != null) state.errMap[k] = +kv[k];
  } else if (line.startsWith('[LINK] ')) {
    const key = (line.slice(7).split(/\s+/)[0] || '').toUpperCase();
    if (!key.includes('>')) return;
    const kv = parseKV(line), lk = link(key);
    ['data','retx','copias','ack','ack_perdido','sin_ack','pendiente','bytes','lat_ack_ms'].forEach(k => { if (kv[k] != null) lk[k] = +kv[k]; });
    lk.latSum = lk.lat_ack_ms * lk.ack; lk.latCnt = lk.ack;
  } else {
    scheduleRender();   // solo el registro cambió
    return;
  }
  sampleSeries();
  scheduleRender();
}

function handleObs(rest) {
  const kind = rest.split(' ')[0], kv = parseKV(rest), dur = +(kv.dur || 0), t = +(kv.t || 0);
  if (kind === 'RX' || kind === 'TX') {
    const own = kind === 'TX';
    own ? state.tx++ : state.rx++;
    addBusy(dur, own);
    const src = (kv.src || '').toUpperCase(), dst = (kv.dst || '').toUpperCase();
    const tipo = kv.tipo || '', nota = kv.nota || '', len = +(kv.len || 0);
    const lat = kv.lat_ms != null ? +kv.lat_ms : null;
    if (tipo === 'DATA' && src && dst) {
      state.airTry += dur;
      const lk = link(src + '>' + dst);
      lk.durSum += dur; lk.durN++;
      if (nota === 'nueva') {
        if (lk.pendiente && dst !== 'F') lk.sin_ack++;
        lk.data++; lk.bytes += len; lk.pendiente = dst !== 'F' ? 1 : 0;
      } else if (nota === 'retx') lk.retx++;
      else if (nota === 'retx_ack_perdido') { lk.retx++; lk.ack_perdido++; }
      else if (nota === 'copia_bcast') lk.copias++;
    } else if (tipo === 'ACK' && src && dst && nota === 'ack') {
      const lk = link(dst + '>' + src);   // el ACK cuenta en el enlace del DATA que confirma
      lk.ack++; lk.pendiente = 0;
      if (lat != null) { lk.latSum += lat; lk.latCnt++; lk.lat_ack_ms = Math.round(lk.latSum / lk.latCnt); }
    }
    pushFeed({t, ev: kind, src, dst, tipo, seq: kv.seq, len, more: kv.more === '1', copia: kv.copia,
              nota, dur: lat != null ? `${dur} ms · ACK a ${lat} ms` : `${dur} ms`,
              level: nota === 'retx' || nota === 'retx_ack_perdido' || nota === 'ack_sin_data' ? 'warn' : ''});
  } else if (kind === 'ERR') {
    const mot = kv.motivo || '?', pk = +(kv.paquetes || 0);
    state.errores++;
    if (mot in state.errMap) state.errMap[mot]++;
    if (mot === 'sin_preambulo') {
      // Sus paquetes ya llegaron como SUELTO: dejan de ser sueltas y solo se suman los gaps
      state.sueltos = Math.max(0, state.sueltos - pk);
      addBusy(Math.max(0, dur - pk * NEC_PKT_MS), false);
      state.airTry += 2 * dur;   // una colisión son al menos dos intentos
    } else {
      addBusy(dur, false);
      state.airTry += dur;
    }
    pushFeed({t, ev: 'ERR', src: (kv.src || '').toUpperCase(), dst: (kv.dst || '').toUpperCase(),
              tipo: kv.tipo || '', seq: kv.seq, len: kv.len, nota: mot === 'sin_preambulo' ? `colisión (${pk} paquetes)` : `${mot} (${pk} paquetes)`,
              dur: `${dur} ms`, level: 'err'});
  } else if (kind === 'SUELTO') {
    state.sueltos++;
    addBusy(NEC_PKT_MS, false);
    pushFeed({t, ev: 'SUELTO', nota: `proto=${kv.proto} addr=${kv.addr} cmd=${kv.cmd}`, dur: `${NEC_PKT_MS} ms`, level: ''});
  } else if (kind === 'PERDIDOS') {
    state.perdidos += +(kv.n || 0);
  }
}

function handleChan(kv) {
  // El resumen de C es la referencia: ventana, ocupación y contadores desde el último R
  const t = +kv.t, v = +kv.ventana_ms;
  if (isFinite(t) && isFinite(v)) {
    state.startMs = t - v;
    if (t > state.nowMs) state.nowMs = t;
    state.busyBase = (+kv.ocupado_pct || 0) * v / 100;
    state.selfBase = (+kv.propio_pct || 0) * v / 100;
    state.busySince = state.selfSince = 0;
  }
  ['rx','tx','errores','sueltos','perdidos'].forEach(k => { if (kv[k] != null) state[k] = +kv[k]; });
}

// ---------------------------------------------------------------- métricas derivadas
function compute() {
  const spanMs = Math.max(0, state.nowMs - state.startMs);
  const airMs = Math.max(0, state.nowMs - state.airStartMs);
  const occ = spanMs > 0 ? Math.min(100, (state.busyBase + state.busySince) * 100 / spanMs) : null;
  const self = spanMs > 0 ? Math.min(100, (state.selfBase + state.selfSince) * 100 / spanMs) : null;
  let uData = 0, uRetx = 0, uAck = 0, uLost = 0, bytes = 0, latW = 0, latN = 0, okAir = 0;
  const perSrc = {};
  for (const lk of Object.values(state.links)) {
    const [s, d] = lk.key.split('>');
    bytes += lk.bytes;
    const avgDur = lk.durN ? lk.durSum / lk.durN : 0;
    if (d === 'F') { okAir += lk.data * avgDur; continue; }
    okAir += Math.max(0, lk.ack - lk.ack_perdido) * avgDur;   // intentos que el emisor dio por buenos
    uData += lk.data; uRetx += lk.retx; uAck += lk.ack; uLost += lk.ack_perdido;
    if (lk.lat_ack_ms > 0 && lk.ack > 0) { latW += lk.lat_ack_ms * lk.ack; latN += lk.ack; }
    perSrc[s] = (perSrc[s] || 0) + lk.data;
  }
  const coll = state.errMap.sin_preambulo;
  const tries = uData + uRetx + 2 * coll, uOk = Math.max(0, uAck - uLost);
  const valid = state.rx + state.tx;
  const xs = Object.values(perSrc).filter(v => v > 0);
  const sum = xs.reduce((a, b) => a + b, 0), sum2 = xs.reduce((a, b) => a + b * b, 0);
  return {
    spanS: spanMs / 1000, occ, self, coll,
    prt: tries > 0 ? Math.min(100, uOk * 100 / tries) : null, uAck, uOk, tries,
    ret: uOk > 0 ? (uRetx + 2 * coll) / uOk : null,
    ackLoss: uAck > 0 ? uLost * 100 / uAck : null, uLost, uRetx,
    lat: latN > 0 ? Math.round(latW / latN) : null,
    valid, per: valid + state.errores > 0 ? state.errores * 100 / (valid + state.errores) : null,
    jain: xs.length >= 2 ? sum * sum / (xs.length * sum2) : null, emitters: xs.length,
    G: airMs >= 1000 ? state.airTry / airMs : null, S: airMs >= 1000 ? okAir / airMs : null,
    goodput: spanMs >= 1000 ? bytes * 1000 / spanMs : null, bytes
  };
}

function sampleSeries(force) {
  const m = compute();
  const sig = [state.rx, state.tx, state.errores, m.uRetx, m.uAck].join('|');
  if ((sig === state.sig && !force) || (m.valid === 0 && state.errores === 0)) return;
  state.sig = sig;
  const push = (k, v) => ts[k].push(v);
  push('t', m.spanS); push('prt', m.prt); push('occ', m.occ); push('per', m.per); push('ackLoss', m.ackLoss);
  push('valid', m.valid); push('retx', m.uRetx); push('err', state.errores); push('lat', m.lat);
  push('G', m.G); push('S', m.S);
  if (ts.t.length > MAX_PTS) for (const k in ts) ts[k].shift();
}

// ---------------------------------------------------------------- registro
function logClass(s) {
  if (/!!|⚠|ERROR|[Ff]allid|incompleto|^\[OBS\] (ERR|PERDIDOS)|líneas perdidas|[Bb]rownout/.test(s)) return 'err';
  if (/Sin ACK|Reintento|nota=retx|nota=ack_sin_data|Backoff tras fallo/.test(s)) return 'warn';
  if (s.startsWith('[OBS]') || s.startsWith('[CHAN') || s.startsWith('[LINK]')) return 'obs';
  if (s.startsWith('[TEST]') || s.startsWith('[GO]')) return 'test';
  if (s.startsWith('[IRETH]') || s.startsWith('[DEBUG')) return 'ir';
  if (s.startsWith('[WEB]') || s.startsWith('[SYS]')) return 'web';
  return 'app';
}
function addLogLine(ms, s) {
  if ($('hideDbg').checked && s.startsWith('[DEBUG')) return;
  const d = document.createElement('div'), t = document.createElement('span'), x = document.createElement('span');
  const c = logClass(s);
  if (c === 'err') d.className = 'e';
  t.className = 't'; t.textContent = (ms / 1000).toFixed(2);
  x.className = 'l-' + c; x.textContent = s;
  d.append(t, x); logEl.appendChild(d); logLines++;
  while (logEl.childElementCount > MAX_LOG) logEl.firstChild.remove();
  $('cnt').textContent = logLines + ' líneas';
  if ($('auto').checked) logEl.scrollTop = logEl.scrollHeight;
}
logEl.addEventListener('scroll', () => { $('auto').checked = logEl.scrollTop + logEl.clientHeight >= logEl.scrollHeight - 4; });
function clearLog() { logEl.textContent = ''; logLines = 0; $('cnt').textContent = '0 líneas'; }
$('clrLog').onclick = clearLog;
function clearView() { initState(state.nowMs); scheduleRender(); }

// ---------------------------------------------------------------- render
function scheduleRender() {
  if (renderPending) return;
  renderPending = true;
  requestAnimationFrame(() => { renderPending = false; renderAll(); });
}
function setKpi(id, cls) { const el = $(id); el.classList.toggle('is-err', cls === 'err'); el.classList.toggle('is-warn', cls === 'warn'); }

function renderAll() {
  const m = compute();
  $('winBadge').textContent = 'ventana ' + fmt(m.spanS, 1, ' s');
  $('k_occ').textContent = fmt(m.occ, 1, ' %');
  $('k_occ_sub').textContent = 'transmitiendo C: ' + fmt(m.self, 1, ' %');
  $('k_prt').textContent = fmt(m.prt, 1, ' %');
  $('k_prt_sub').textContent = `${m.uOk} confirmados / ${m.tries} intentos (2 por colisión)`;
  $('k_ret').textContent = fmt(m.ret, 2);
  $('k_ret_sub').textContent = `ACK perdidos: ${m.uLost} (${fmt(m.ackLoss, 1, ' %')})`;
  setKpi('kc_ret', m.ret != null && m.ret > 0 ? 'warn' : '');
  $('k_err').textContent = state.errores;
  $('k_err_sub').textContent = `colisiones: ${m.coll} · sueltas: ${state.sueltos}`;
  setKpi('kc_err', state.errores > 0 || state.perdidos > 0 ? 'err' : '');
  $('k_lat').textContent = fmt(m.lat, 0, ' ms');
  $('k_jain').textContent = fmt(m.jain, 3);
  $('k_jain_sub').textContent = m.emitters >= 2 ? `${m.emitters} emisores unicast` : 'hacen falta 2 emisores';
  $('k_mac').textContent = m.S == null ? '—' : `${fmt(m.S, 2)} / ${fmt(m.G, 2)}`;
  $('k_mac_sub').textContent = 'goodput ' + fmt(m.goodput, 2, ' B/s');
  $('k_frm').textContent = m.valid;
  $('k_frm_sub').textContent = `escuchadas ${state.rx} · de C ${state.tx} · ${m.bytes} B`;

  $('perTag').textContent = 'tramas rotas: ' + fmt(m.per, 1, ' %') + ' de las vistas';
  for (const k in state.errMap) { $('e_' + k).textContent = state.errMap[k]; $('c_' + k).classList.toggle('on', state.errMap[k] > 0); }
  $('e_sueltos').textContent = state.sueltos; $('c_sueltos').classList.toggle('on', state.sueltos > 0);
  $('e_perdidos').textContent = state.perdidos; $('c_perdidos').classList.toggle('on', state.perdidos > 0);

  const links = Object.values(state.links).sort((a, b) => a.key.localeCompare(b.key));
  $('linkCountTag').textContent = links.length ? links.length + ' enlace(s)' : 'sin enlaces todavía';
  $('linkBody').innerHTML = links.length === 0
    ? '<tr><td colspan="9" style="text-align:center;color:var(--ink-3);padding:16px">Esperando tramas…</td></tr>'
    : links.map(lk => {
        const [s, d] = lk.key.split('>'), b = d === 'F', att = lk.data + lk.retx;
        const n = (v, cls) => v > 0 ? `<td class="${cls}">${v}</td>` : '<td>0</td>';
        return `<tr><td>${nodeLbl(s)} → ${nodeLbl(d)}</td><td>${lk.data}</td>${n(lk.retx, 'n-warn')}` +
          `<td>${b ? '—' : lk.ack}</td>${n(lk.ack_perdido, 'n-warn')}${n(lk.sin_ack, 'n-err')}` +
          `<td>${b ? lk.copias + ' copias' : (att ? fmt(Math.max(0, lk.ack - lk.ack_perdido) * 100 / att, 1, ' %') : '—')}</td>` +
          `<td>${lk.bytes} B</td><td>${lk.lat_ack_ms > 0 ? lk.lat_ack_ms + ' ms' : '—'}</td></tr>`;
      }).join('');

  $('obsCountTag').textContent = state.obsTotal + ' eventos';
  $('obsBody').innerHTML = state.feed.length === 0
    ? '<tr><td colspan="9" style="text-align:center;color:var(--ink-3);padding:16px">Sin eventos todavía.</td></tr>'
    : state.feed.map(ev => {
        const badge = ev.level === 'err' ? '<span class="pill err">ERR</span>'
          : ev.ev === 'TX' ? '<span class="pill tx">TX de C</span>'
          : ev.ev === 'SUELTO' ? '<span class="pill">suelta</span>' : '<span class="pill">RX</span>';
        const flags = [ev.more ? 'more' : '', ev.dst === 'F' && ev.copia != null ? 'copia ' + esc(ev.copia) : ''].filter(Boolean).join(' · ');
        return `<tr class="${ev.level === 'err' ? 'row-err' : ''}"><td>${fmt(ev.t / 1000, 2)}</td><td>${badge}</td>` +
          `<td>${ev.src ? nodeLbl(ev.src) + ' → ' + nodeLbl(ev.dst) : '—'}</td><td>${esc(ev.tipo || '—')}</td>` +
          `<td>${esc(ev.seq ?? '—')}</td><td>${ev.len != null ? esc(ev.len) + ' B' : '—'}</td><td>${flags || '—'}</td>` +
          `<td class="${ev.level === 'warn' ? 'n-warn' : ev.level === 'err' ? 'n-err' : ''}">${esc(ev.nota)}</td><td>${esc(ev.dur)}</td></tr>`;
      }).join('');

  drawCharts();
}

// ---------------------------------------------------------------- gráficos (canvas)
// Un solo eje Y por gráfico; series con la paleta categórica en orden fijo (s1..s4);
// grilla y ejes en líneas finas; valor actual de cada serie en la leyenda; tooltip al pasar.
const CHARTS = {
  ch_pct: {legend: 'lg_pct', yMax: () => 100, unit: ' %', axis: ' %', dec: 1, series: [
    {k: 'prt', name: 'éxito ida y vuelta', c: '--s1'}, {k: 'occ', name: 'ocupación', c: '--s2'},
    {k: 'per', name: 'tramas rotas', c: '--s3'}, {k: 'ackLoss', name: 'ACK perdidos', c: '--s4'}]},
  ch_cnt: {legend: 'lg_cnt', yMax: () => niceMax(Math.max(4, ...ts.valid, ...ts.retx, ...ts.err)), unit: '', axis: '', dec: 0, series: [
    {k: 'valid', name: 'válidas', c: '--s1'}, {k: 'retx', name: 'retransmisiones', c: '--s2'},
    {k: 'err', name: 'colisiones y rotas', c: '--s3'}]},
  ch_lat: {yMax: () => niceMax(Math.max(900, ...ts.lat.filter(v => v != null))), unit: ' ms', axis: ' ms', dec: 0, series: [
    {k: 'lat', name: 'latencia', c: '--s1'}]}
};
const hover = {};

function niceMax(v) {
  const raw = v * 1.1 / 4, p = Math.pow(10, Math.floor(Math.log10(raw)));
  return 4 * [1, 2, 5, 10].map(k => k * p).find(st => st >= raw);
}
function prep(c) {
  const r = c.getBoundingClientRect(), dpr = window.devicePixelRatio || 1;
  const w = Math.max(1, Math.round(r.width * dpr)), h = Math.max(1, Math.round(r.height * dpr));
  if (c.width !== w || c.height !== h) { c.width = w; c.height = h; }
  const ctx = c.getContext('2d'); ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, r.width, r.height);
  ctx.font = '11px system-ui,-apple-system,"Segoe UI",sans-serif';
  return {ctx, W: r.width, H: r.height};
}
function frame(ctx, W, H, yMax, fmtY, xLabels) {
  const labels = [0, 1, 2, 3, 4].map(i => fmtY(yMax * (1 - i / 4)));
  const lw = Math.max(...labels.map(t => ctx.measureText(t).width));
  const g = {l: Math.ceil(lw) + 10, r: 12, t: 10, b: 22}; g.w = W - g.l - g.r; g.h = H - g.t - g.b;
  ctx.lineWidth = 1; ctx.fillStyle = css('--ink-2'); ctx.textAlign = 'right'; ctx.textBaseline = 'middle';
  for (let i = 0; i <= 4; i++) {
    const y = Math.round(g.t + g.h * i / 4) + .5;
    ctx.strokeStyle = i === 4 ? css('--axis') : css('--grid');
    ctx.beginPath(); ctx.moveTo(g.l, y); ctx.lineTo(W - g.r, y); ctx.stroke();
    ctx.fillText(labels[i], g.l - 6, y);
  }
  ctx.textBaseline = 'alphabetic';
  if (xLabels) { ctx.textAlign = 'left'; ctx.fillText(xLabels[0], g.l, H - 6); ctx.textAlign = 'right'; ctx.fillText(xLabels[1], W - g.r, H - 6); }
  return g;
}

function drawLines(id) {
  const cfg = CHARTS[id], c = $(id), {ctx, W, H} = prep(c), N = ts.t.length, yMax = cfg.yMax();
  const g = frame(ctx, W, H, yMax, v => fmt(v, 0) + cfg.axis,
                  N ? [fmt(ts.t[0], 0, ' s'), fmt(ts.t[N - 1], 0, ' s')] : null);
  cfg.geo = {g, N};
  if (cfg.legend) $(cfg.legend).innerHTML = cfg.series.map(s => {
    const last = N ? ts[s.k][N - 1] : null;
    return `<span><i style="background:${css(s.c)}"></i>${s.name} <b>${fmt(last, cfg.dec, cfg.unit)}</b></span>`;
  }).join('');
  if (!N) {
    ctx.fillStyle = css('--ink-3'); ctx.textAlign = 'center';
    ctx.fillText('Esperando tráfico en el canal…', g.l + g.w / 2, g.t + g.h / 2); return;
  }
  const X = i => N === 1 ? g.l + g.w / 2 : g.l + g.w * i / (N - 1);
  const Y = v => g.t + g.h - Math.min(1, Math.max(0, v / yMax)) * g.h;
  const hi = hover[id];
  if (hi != null && hi < N) {
    ctx.strokeStyle = css('--axis'); ctx.beginPath(); ctx.moveTo(Math.round(X(hi)) + .5, g.t); ctx.lineTo(Math.round(X(hi)) + .5, g.t + g.h); ctx.stroke();
  }
  cfg.series.forEach(s => {
    const arr = ts[s.k], col = css(s.c);
    ctx.strokeStyle = col; ctx.lineWidth = 2; ctx.lineJoin = 'round'; ctx.beginPath();
    let pen = false;
    for (let i = 0; i < N; i++) {
      if (arr[i] == null) { pen = false; continue; }
      pen ? ctx.lineTo(X(i), Y(arr[i])) : ctx.moveTo(X(i), Y(arr[i])); pen = true;
    }
    ctx.stroke();
    const k = hi != null && hi < N ? hi : N - 1;
    if (arr[k] != null) {
      ctx.fillStyle = css('--surface'); ctx.beginPath(); ctx.arc(X(k), Y(arr[k]), 5, 0, 7); ctx.fill();
      ctx.fillStyle = col; ctx.beginPath(); ctx.arc(X(k), Y(arr[k]), 3.5, 0, 7); ctx.fill();
    }
  });
}

const MODELS = [
  {name: 'ALOHA puro', dash: [2, 3], fn: G => G * Math.exp(-2 * G)},
  {name: 'ALOHA ranurado', dash: [7, 4], fn: G => G * Math.exp(-G)},
  {name: 'ranurado, N = 3', dash: [1, 4], fn: G => { const q = Math.min(1, G / 3); return 3 * q * (1 - q) ** 2; }},
  {name: 'CSMA no persistente, a = 0,12', dash: [], fn: G => { const a = .12, e = Math.exp(-a * G); return G * e / (G * (1 + 2 * a) + e); }}
];
function drawMac() {
  const c = $('ch_mac'), {ctx, W, H} = prep(c), gMax = 3, sMax = 1;
  const g = frame(ctx, W, H, sMax, v => fmt(v, 2), ['G = 0', 'G = 3']);
  const X = G => g.l + Math.min(1, G / gMax) * g.w, Y = S => g.t + g.h - Math.min(1, S / sMax) * g.h;
  ctx.strokeStyle = css('--ink-3'); ctx.lineWidth = 1.5;
  MODELS.forEach(mo => {
    ctx.setLineDash(mo.dash); ctx.beginPath();
    for (let k = 0; k <= 90; k++) { const G = gMax * k / 90; k ? ctx.lineTo(X(G), Y(mo.fn(G))) : ctx.moveTo(X(G), Y(mo.fn(G))); }
    ctx.stroke();
  });
  ctx.setLineDash([]);
  const pts = []; for (let i = 0; i < ts.G.length; i++) if (ts.G[i] != null) pts.push([ts.G[i], ts.S[i], ts.t[i]]);
  const col = css('--s1');
  pts.forEach((p, i) => {
    const last = i === pts.length - 1, r = last ? 5 : 3.5;
    ctx.fillStyle = css('--surface'); ctx.beginPath(); ctx.arc(X(p[0]), Y(p[1]), r + 2, 0, 7); ctx.fill();
    ctx.globalAlpha = last ? 1 : .55; ctx.fillStyle = col; ctx.beginPath(); ctx.arc(X(p[0]), Y(p[1]), r, 0, 7); ctx.fill(); ctx.globalAlpha = 1;
  });
  CHARTS.ch_mac = {geo: {g, pts, X, Y}};
  const lastP = pts[pts.length - 1];
  $('lg_mac').innerHTML = `<span><i style="background:${col};height:8px;width:8px;border-radius:50%"></i>medido <b>${lastP ? 'S ' + fmt(lastP[1], 2) + ' · G ' + fmt(lastP[0], 2) : '—'}</b></span>` +
    MODELS.map(mo => `<span><svg width="18" height="4"><line x1="0" y1="2" x2="18" y2="2" stroke="${css('--ink-3')}" stroke-width="1.5" stroke-dasharray="${mo.dash.join(' ')}"/></svg>${mo.name}</span>`).join('');
}

function drawCharts() { drawLines('ch_pct'); drawLines('ch_cnt'); drawLines('ch_lat'); drawMac(); }

function tipFor(id, mx, my) {
  const cfg = CHARTS[id]; if (!cfg || !cfg.geo) return null;
  if (id === 'ch_mac') {
    const {pts, X, Y} = cfg.geo; let best = null, bd = 24 * 24;
    pts.forEach(p => { const d = (X(p[0]) - mx) ** 2 + (Y(p[1]) - my) ** 2; if (d < bd) { bd = d; best = p; } });
    return best && `<i style="background:${css('--s1')}"></i>t ${fmt(best[2], 1, ' s')} · S ${fmt(best[1], 2)} · G ${fmt(best[0], 2)}`;
  }
  const {g, N} = cfg.geo; if (!N) return null;
  const i = N === 1 ? 0 : Math.round(Math.min(1, Math.max(0, (mx - g.l) / g.w)) * (N - 1));
  hover[id] = i; drawLines(id);
  return `<div style="color:var(--ink-2)">t = ${fmt(ts.t[i], 1, ' s')}</div>` + cfg.series.map(s =>
    `<div><i style="background:${css(s.c)}"></i>${s.name}: <b>${fmt(ts[s.k][i], cfg.dec, cfg.unit)}</b></div>`).join('');
}
document.querySelectorAll('.chart').forEach(wrap => {
  const c = wrap.querySelector('canvas'), tip = wrap.querySelector('.tip');
  const move = e => {
    const r = c.getBoundingClientRect(), p = e.touches ? e.touches[0] : e;
    const html = tipFor(c.id, p.clientX - r.left, p.clientY - r.top);
    if (!html) { tip.style.display = 'none'; return; }
    tip.innerHTML = html; tip.style.display = 'block';
    const x = p.clientX - r.left, w = tip.offsetWidth;
    tip.style.left = Math.max(0, Math.min(r.width - w, x + 12 + w > r.width ? x - w - 12 : x + 12)) + 'px';
    tip.style.top = '8px';
  };
  const leave = () => { tip.style.display = 'none'; if (hover[c.id] != null) { hover[c.id] = null; if (CHARTS[c.id] && CHARTS[c.id].series) drawLines(c.id); } };
  c.addEventListener('mousemove', move); c.addEventListener('touchstart', move, {passive: true});
  c.addEventListener('touchmove', move, {passive: true}); c.addEventListener('mouseleave', leave); c.addEventListener('touchend', leave);
});
window.addEventListener('resize', scheduleRender);
matchMedia('(prefers-color-scheme: dark)').addEventListener('change', scheduleRender);

// ---------------------------------------------------------------- CSV
const CSV_HDR = 'fecha,hora,ventana_s,ocupado_pct,propio_C_pct,p_rt_C_pct,tramas_rotas_pct,reintentos_por_trama,ack_perdidos_pct,lat_ack_ms,jain,G,S,goodput_Bps,rx_validas,tx_C,errores,colisiones,checksum,sueltas,perdidos,bytes';
function csvRow() {
  const m = compute(), now = new Date(), n = (v, d) => v == null || !isFinite(v) ? '' : v.toFixed(d);
  return [now.toISOString().slice(0, 10), now.toTimeString().slice(0, 8), n(m.spanS, 1), n(m.occ, 1), n(m.self, 1), n(m.prt, 1),
    n(m.per, 1), n(m.ret, 2), n(m.ackLoss, 1), m.lat ?? '', n(m.jain, 3), n(m.G, 3), n(m.S, 3), n(m.goodput, 2),
    state.rx, state.tx, state.errores, m.coll, state.errMap.checksum, state.sueltos, state.perdidos, m.bytes].join(',');
}
function saveSnapshot() { savedRuns.push(csvRow()); $('savedCnt').textContent = savedRuns.length; }
function exportCSV() {
  const rows = savedRuns.length ? savedRuns : [csvRow()], now = new Date();
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([CSV_HDR + '\n' + rows.join('\n') + '\n'], {type: 'text/csv;charset=utf-8'}));
  a.download = `monitor_canal_${now.toISOString().slice(0, 10)}_${now.toTimeString().slice(0, 8).replace(/:/g, '')}.csv`;
  a.click();
}

// ---------------------------------------------------------------- conexión
function setStatus(cls, txt) { $('dot').className = cls; $('stt').textContent = txt; }
// Reloj de C estimado: último millis() recibido + lo que pasó desde entonces. Así la ocupación
// y G/S bajan solos cuando el canal queda quieto, igual que el O de C en ese momento.
let clockMs = 0, clockAt = 0;
setInterval(() => {
  if (!ws || ws.readyState !== 1 || !clockMs || !state.startMs) return;
  const est = clockMs + Math.round(performance.now() - clockAt);
  if (est > state.nowMs) { state.nowMs = est; scheduleRender(); }
}, 1000);
function connectWS() {
  ws = new WebSocket('ws://' + location.hostname + ':81/');
  ws.onopen = () => {
    // Al conectarse, C reenvía sus últimas ~200 líneas: se arranca de cero para no contarlas dos veces
    initState(0); clearLog(); clockMs = 0; scheduleRender();
    setStatus('on', 'en vivo');
  };
  ws.onclose = () => { setStatus('lost', 'sin conexión, reintentando…'); setTimeout(connectWS, 2000); };
  ws.onmessage = e => {
    const i = e.data.indexOf(' ');
    if (i > 0 && /^\d+$/.test(e.data.slice(0, i))) { clockMs = +e.data.slice(0, i); clockAt = performance.now(); processLine(clockMs, e.data.slice(i + 1)); }
    else processLine(0, e.data);
  };
}

// ---------------------------------------------------------------- demo (solo sin la placa)
// Tramo real del log del 2026-12-04 (pruebas/2026-12-04/sesion_arreglos_observador.log):
// corrida con GO, A <-> B, tres colisiones y el resumen de O.
const DEMO_LINES = [
  [27525, "[APP] Estadísticas reseteadas"],
  [30755, "[GO] Emitiendo GO, inicio en 3 s"],
  [30975, "[IRETH] TX: dst=0xF seq=13 len=2 copia=1/3"],
  [32025, "[IRETH] TX: dst=0xF seq=13 len=2 copia=2/3"],
  [33085, "[IRETH] TX: dst=0xF seq=13 len=2 copia=3/3"],
  [33855, "[IRETH] Broadcast enviado (3/3 copias)"],
  [33855, "[GO] origen=0x3 copia=0 ref_ms=31711 inicio_en_ms=861 corrida=ninguna"],
  [33855, "[OBS] TX t=30971 dur=740 src=3 dst=F tipo=DATA seq=13 len=2 more=0 copia=0 nota=nueva"],
  [33975, "[OBS] TX t=32030 dur=740 src=3 dst=F tipo=DATA seq=13 len=2 more=0 copia=1 nota=copia_bcast"],
  [33975, "[OBS] TX t=33089 dur=740 src=3 dst=F tipo=DATA seq=13 len=2 more=0 copia=2 nota=copia_bcast"],
  [35195, "[OBS] SUELTO t=35031 proto=0 addr=0x00 cmd=0x00"],
  [35355, "[OBS] SUELTO t=35199 proto=0 addr=0x00 cmd=0x00"],
  [35525, "[OBS] SUELTO t=35368 proto=2 addr=0x00 cmd=0x00"],
  [35705, "[OBS] SUELTO t=35536 proto=0 addr=0x00 cmd=0x00"],
  [35875, "[OBS] SUELTO t=35704 proto=0 addr=0x00 cmd=0x00"],
  [36275, "[OBS] ERR t=35031 dur=741 motivo=sin_preambulo paquetes=5"],
  [38455, "[OBS] SUELTO t=38293 proto=0 addr=0x00 cmd=0x00"],
  [38625, "[OBS] SUELTO t=38462 proto=0 addr=0x00 cmd=0x00"],
  [38785, "[OBS] SUELTO t=38630 proto=2 addr=0x00 cmd=0x00"],
  [38975, "[OBS] SUELTO t=38799 proto=0 addr=0x00 cmd=0x00"],
  [39135, "[OBS] SUELTO t=38967 proto=0 addr=0x00 cmd=0x00"],
  [39525, "[OBS] ERR t=38293 dur=742 motivo=sin_preambulo paquetes=5"],
  [42975, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [42975, "[OBS] RX t=42138 dur=741 src=1 dst=2 tipo=DATA seq=14 len=2 more=0 copia=0 nota=nueva"],
  [43785, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [43785, "[OBS] RX t=43110 dur=573 src=2 dst=1 tipo=ACK seq=14 len=0 more=0 copia=0 nota=ack lat_ms=804"],
  [45375, "[OBS] SUELTO t=45208 proto=0 addr=0x00 cmd=0x00"],
  [45535, "[OBS] SUELTO t=45376 proto=2 addr=0x00 cmd=0x00"],
  [45705, "[OBS] SUELTO t=45545 proto=0 addr=0x00 cmd=0x00"],
  [45875, "[OBS] SUELTO t=45713 proto=6 addr=0x98 cmd=0x07"],
  [46055, "[OBS] SUELTO t=45882 proto=0 addr=0x00 cmd=0x00"],
  [46445, "[OBS] ERR t=45208 dur=742 motivo=sin_preambulo paquetes=5"],
  [49285, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [49295, "[OBS] RX t=48451 dur=740 src=1 dst=2 tipo=DATA seq=15 len=2 more=0 copia=0 nota=nueva"],
  [50095, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [50095, "[OBS] RX t=49422 dur=574 src=2 dst=1 tipo=ACK seq=15 len=0 more=0 copia=0 nota=ack lat_ms=805"],
  [51505, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [51505, "[OBS] RX t=50671 dur=742 src=2 dst=1 tipo=DATA seq=15 len=2 more=0 copia=0 nota=nueva"],
  [52315, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [52315, "[OBS] RX t=51643 dur=572 src=1 dst=2 tipo=ACK seq=15 len=0 more=0 copia=0 nota=ack lat_ms=802"],
  [53575, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [53575, "[OBS] RX t=52737 dur=741 src=1 dst=2 tipo=DATA seq=0 len=2 more=0 copia=0 nota=nueva"],
  [54395, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [54395, "[OBS] RX t=53709 dur=573 src=2 dst=1 tipo=ACK seq=0 len=0 more=0 copia=0 nota=ack lat_ms=804"],
  [55635, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [55635, "[OBS] RX t=54804 dur=742 src=2 dst=1 tipo=DATA seq=0 len=2 more=0 copia=0 nota=nueva"],
  [56455, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [56455, "[OBS] RX t=55776 dur=572 src=1 dst=2 tipo=ACK seq=0 len=0 more=0 copia=0 nota=ack lat_ms=802"],
  [57615, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [57615, "[OBS] RX t=56870 dur=741 src=1 dst=2 tipo=DATA seq=1 len=2 more=0 copia=0 nota=nueva"],
  [57615, "[CHAN] t=57611 ventana_ms=30177 ocupado_pct=39.0 propio_pct=7.4 rx=11 tx=3 errores=3 sueltos=0 perdidos=0"],
  [57635, "[CHAN-ERR] hdr_timeout=0 len_timeout=0 len_invalido=0 payload_timeout=0 cs_timeout=0 end_invalido=0 checksum=0 sin_preambulo=3"],
  [57635, "[LINK] 3>F data=1 retx=0 copias=2 ack=0 ack_perdido=0 sin_ack=0 pendiente=0 bytes=2 lat_ack_ms=0"],
  [57755, "[LINK] 1>2 data=4 retx=0 copias=0 ack=3 ack_perdido=0 sin_ack=0 pendiente=1 bytes=8 lat_ack_ms=804"],
  [57755, "[LINK] 2>1 data=2 retx=0 copias=0 ack=2 ack_perdido=0 sin_ack=0 pendiente=0 bytes=4 lat_ack_ms=802"],
  [58525, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [58525, "[OBS] RX t=57842 dur=573 src=2 dst=1 tipo=ACK seq=1 len=0 more=0 copia=0 nota=ack lat_ms=804"],
  [59585, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [59585, "[OBS] RX t=58737 dur=742 src=2 dst=1 tipo=DATA seq=1 len=2 more=0 copia=0 nota=nueva"],
  [60385, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [60385, "[OBS] RX t=59709 dur=573 src=1 dst=2 tipo=ACK seq=1 len=0 more=0 copia=0 nota=ack lat_ms=803"],
  [61435, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [61435, "[OBS] RX t=60604 dur=740 src=1 dst=2 tipo=DATA seq=2 len=2 more=0 copia=0 nota=nueva"],
  [62255, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [62255, "[OBS] RX t=61575 dur=573 src=2 dst=1 tipo=ACK seq=2 len=0 more=0 copia=0 nota=ack lat_ms=804"],
  [63505, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [63505, "[OBS] RX t=62672 dur=742 src=2 dst=1 tipo=DATA seq=2 len=2 more=0 copia=0 nota=nueva"],
  [64325, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [64325, "[OBS] RX t=63644 dur=572 src=1 dst=2 tipo=ACK seq=2 len=0 more=0 copia=0 nota=ack lat_ms=802"],
  [66575, "[IRETH] Frame para otro nodo (dst=0x1), ignorando"],
  [66575, "[OBS] RX t=65729 dur=741 src=2 dst=1 tipo=DATA seq=3 len=2 more=0 copia=0 nota=nueva"],
  [67375, "[IRETH] Frame para otro nodo (dst=0x2), ignorando"],
  [67375, "[OBS] RX t=66701 dur=572 src=1 dst=2 tipo=ACK seq=3 len=0 more=0 copia=0 nota=ack lat_ms=803"],
  [86525, "[CHAN] t=86525 ventana_ms=59091 ocupado_pct=29.8 propio_pct=3.8 rx=20 tx=3 errores=3 sueltos=0 perdidos=0"],
  [86525, "[CHAN-ERR] hdr_timeout=0 len_timeout=0 len_invalido=0 payload_timeout=0 cs_timeout=0 end_invalido=0 checksum=0 sin_preambulo=3"],
  [86545, "[LINK] 3>F data=1 retx=0 copias=2 ack=0 ack_perdido=0 sin_ack=0 pendiente=0 bytes=2 lat_ack_ms=0"],
  [86545, "[LINK] 1>2 data=5 retx=0 copias=0 ack=5 ack_perdido=0 sin_ack=0 pendiente=0 bytes=10 lat_ack_ms=804"],
  [86655, "[LINK] 2>1 data=5 retx=0 copias=0 ack=5 ack_perdido=0 sin_ack=0 pendiente=0 bytes=10 lat_ack_ms=802"]
];
let demoTimer = null;
function toggleDemo() {
  if (demoTimer) { clearTimeout(demoTimer); demoTimer = null; $('btnDemo').textContent = 'Reproducir demo'; setStatus('', 'sin placa (demo)'); return; }
  initState(0); clearLog(); let i = 0;
  $('btnDemo').textContent = 'Detener demo'; setStatus('on', 'demo · log real 2026-12-04');
  const step = () => {
    if (i >= DEMO_LINES.length) { demoTimer = null; $('btnDemo').textContent = 'Reproducir demo'; return; }
    const [ms, txt] = DEMO_LINES[i++]; processLine(ms, txt);
    const next = DEMO_LINES[i]; demoTimer = setTimeout(step, next ? Math.min(900, Math.max(30, (next[0] - ms) / 4)) : 0);
  };
  step();
}

scheduleRender();
if (OFFLINE) { $('btnDemo').hidden = false; setStatus('', 'sin placa (demo)'); }
else connectWS();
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
=======
>>>>>>> catedra/main
// Setup
// ============================================================

void setup() {
    Serial.begin(115200);
    delay(500);

    Serial.println(F("===================================="));
    Serial.println(F("  IREthernet — Nodo 0x3 (ESP32)     "));
    Serial.println(F("===================================="));

<<<<<<< HEAD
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

=======
    SETUP_SIMULATED_POWER();
    IREthernet.begin(MY_ADDR, IR_SEND_PIN, IR_RECV_PIN);

>>>>>>> catedra/main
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
<<<<<<< HEAD
    checkReasmTimeouts();
    obsDrain();
    obsPeriodicSummary();

    // --- Corrida armada: arrancar en el instante acordado por el GO ---
    if (runPending && (long)(millis() - runStartMs) >= 0) {
        runPending = runArmed = false;
        runTest(runDst, runN, true);
    }
=======
>>>>>>> catedra/main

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
