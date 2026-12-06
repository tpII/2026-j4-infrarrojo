/**
 * IREthernet.h
 * 
 * Protocolo de acceso al medio IR tipo Ethernet (CSMA/CA).
 * Implementado sobre protocolo NEC usando la librería IRremote.
 * 
 * Ver docs/protocol.md para la especificación completa.
 * 
 * Uso básico:
 *   IREthernet.begin(MY_ADDR, SEND_PIN, RECV_PIN);
 *
 *   // Enviar (en loop o cuando sea necesario)
 *   uint8_t data[] = {0x01, 0x02};
 *   IREthernet.send(0x3, data, 2);
 *
 *   // Recibir (en loop)
 *   IRFrame frame;
 *   if (IREthernet.receive(frame)) {
 *       // procesar frame.payload[0..frame.len-1]
 *   }
 * 
 * Proyecto: TdP2 2026 — IREthernet
 */

#pragma once

#include <Arduino.h>

// ============================================================
// Constantes del protocolo
// ============================================================

/** Bytes de preamble (addr=0xAA, cmd=0x55) marcan inicio de trama IREthernet */
#define IRETH_PREAMBLE_ADDR  0xAA
#define IRETH_PREAMBLE_CMD   0x55

/** Byte final del frame en el campo cmd del último paquete */
#define IRETH_END_CMD        0xEE

/** Tipos de frame (4 bits, van en TYPE[3:0]) */
#define IRETH_TYPE_DATA    0x0   ///< Trama de datos (espera ACK)
#define IRETH_TYPE_ACK     0x1   ///< Confirmación de recepción
#define IRETH_TYPE_NAK     0x2   ///< Error en recepción
#define IRETH_TYPE_BEACON  0x3   ///< Anuncio de presencia (futuro)

<<<<<<< HEAD
/** Bits del campo FLAGS */
#define IRETH_FLAG_MORE    0x01  ///< More Fragments: el emisor sigue con otra trama del mismo mensaje

/**
 * Bits 1–2 de FLAGS: índice de copia de una trama broadcast (0, 1, 2). Permite que un
 * receptor que se perdió las primeras copias sepa cuánto tiempo pasó desde la primera
 * (referencia común de tiempo para el arranque coordinado GO).
 */
#define IRETH_FLAG_COPY_MASK   0x06
#define IRETH_FLAG_COPY_SHIFT  1
#define IRETH_FLAG_COPY(flags) (((flags) & IRETH_FLAG_COPY_MASK) >> IRETH_FLAG_COPY_SHIFT)

=======
>>>>>>> catedra/main
/** Dirección especial de broadcast (todos los nodos) */
#define IRETH_ADDR_BROADCAST  0xF

/** Payload máximo en bytes */
#define IRETH_MAX_PAYLOAD  8

// ============================================================
// Parámetros CSMA/CA
// ============================================================

/** SIFS: tiempo mínimo entre trama y ACK (ms) */
#define IRETH_SIFS_MS         120

/** DIFS: período de escucha antes de transmitir (ms) */
#define IRETH_DIFS_MS         200

<<<<<<< HEAD
/**
 * Slot time: unidad de backoff (ms). Debe superar el tiempo que tarda un nodo en
 * detectar una transmisión ajena (~170 ms: 100 ms de pausa inicial en sendFrame +
 * 67 ms del paquete NEC de preamble); si no, dos nodos en slots contiguos colisionan.
 */
#define IRETH_SLOT_MS         200
=======
/** Slot time: unidad de backoff (ms) */
#define IRETH_SLOT_MS         100
>>>>>>> catedra/main

/** Contention Window mínima (slots) */
#define IRETH_CW_MIN          2

/** Contention Window máxima (slots) */
#define IRETH_CW_MAX          16

/** Reintentos máximos antes de declarar error */
#define IRETH_MAX_RETRY       5

/** Timeout de espera de ACK tras transmitir (ms) */
#define IRETH_ACK_TIMEOUT_MS  2000

/** Gap entre paquetes NEC dentro de una trama (ms) */
#define IRETH_INTER_PKT_MS    100

<<<<<<< HEAD
/**
 * Timeout de espera de cada paquete NEC dentro de una trama (ms). Los paquetes llegan
 * cada ~170 ms (67 ms de NEC + INTER_PKT); si falta uno, la trama se abandona rápido
 * para no tomar el preamble de la trama siguiente como parte de la rota.
 */
#define IRETH_PKT_TIMEOUT_MS  400

/**
 * NAV (carrier sense virtual): tras escuchar un DATA unicast dirigido a otro nodo, el
 * canal se considera ocupado durante este tiempo para no pisar el ACK del destino
 * (SIFS 120 + pausa 100 + 4 paquetes NEC con sus gaps ≈ 790 ms, más margen).
 */
#define IRETH_NAV_MS          1000

/**
 * NAV si la trama trae IRETH_FLAG_MORE: se suman ~400 ms para que el próximo fragmento
 * del emisor se escuche antes de que termine el DIFS de quien espera, y así el mensaje
 * fragmentado se complete sin colisiones (como las ráfagas de fragmentos de 802.11).
 */
#define IRETH_NAV_MORE_MS     1400

/**
 * Al terminar un mensaje (trama sin IRETH_FLAG_MORE) el emisor espera este tiempo antes
 * de su próxima trama, para que un nodo que estaba esperando pueda tomar el canal.
 * Sin esto, un emisor con tráfico continuo deja sin acceso a los demás (starvation).
 */
#define IRETH_YIELD_MS        1000

/** Máximas esperas por canal ocupado/NAV antes de abandonar (no cuentan como reintentos) */
#define IRETH_MAX_DEFER       10

/** Copias de cada trama broadcast (no hay ACK; los receptores descartan las repetidas) */
#define IRETH_BCAST_REPEAT    3

/** Tramas que se pueden guardar si llegan mientras este nodo está transmitiendo */
#define IRETH_RX_QUEUE_LEN    3

// ============================================================
// Duraciones (para la referencia de tiempo del broadcast)
// ============================================================

/** Duración de un paquete NEC (líder + 32 bits con complemento + stop) */
#define IRETH_NEC_PKT_MS      68

/** Paquetes NEC de una trama: preamble, DST/SRC, LEN/FLAGS, payload (2 B c/u), checksum */
#define IRETH_FRAME_PKTS(len) (4 + ((len) + 1) / 2)

/** Duración de sendFrame(): pausa inicial, paquetes con sus gaps y la espera final de 20 ms */
#define IRETH_FRAME_MS(len)   (IRETH_INTER_PKT_MS + IRETH_FRAME_PKTS(len) * IRETH_NEC_PKT_MS + \
                               (IRETH_FRAME_PKTS(len) - 1) * IRETH_INTER_PKT_MS + 20)

/**
 * Período entre copias de un broadcast con el canal libre: la trama, el DIFS de la copia
 * siguiente y lo que tarda el log. IRETH_BCAST_EXTRA_MS se midió en hardware.
 */
#define IRETH_BCAST_EXTRA_MS  0
#define IRETH_BCAST_PERIOD_MS(len) (IRETH_FRAME_MS(len) + IRETH_DIFS_MS + IRETH_BCAST_EXTRA_MS)

=======
>>>>>>> catedra/main
// ============================================================
// Estructura de trama
// ============================================================

/**
 * Representación en memoria de una trama IREthernet.
 * Se construye y parsea a partir de secuencias de paquetes NEC.
 */
struct IRFrame {
    uint8_t dst;                        ///< Dirección destino (4 bits)
    uint8_t src;                        ///< Dirección origen (4 bits)
    uint8_t type;                       ///< Tipo de frame (4 bits)
    uint8_t seq;                        ///< Número de secuencia (4 bits)
    uint8_t len;                        ///< Longitud del payload (0–IRETH_MAX_PAYLOAD)
<<<<<<< HEAD
    uint8_t flags;                      ///< Flags de control (IRETH_FLAG_*)
    uint8_t payload[IRETH_MAX_PAYLOAD]; ///< Bytes de payload
    uint8_t checksum;                   ///< XOR checksum calculado
    bool    valid;                      ///< true si el frame fue parseado sin errores
    unsigned long rxMs;                 ///< millis() al terminar de recibirla (tramas recibidas)
};

// ============================================================
// Observación del canal (solo ESP32: la usa el nodo monitor)
// ============================================================

#if defined(ESP32)
#define IRETH_OBSERVER 1
#endif

#ifdef IRETH_OBSERVER
/** Tipo de evento observado */
#define IRETH_OBS_RX     1  ///< trama válida recibida (de cualquier origen y destino)
#define IRETH_OBS_TX     2  ///< trama emitida por este nodo (durante la emisión está sordo)
#define IRETH_OBS_ERR    3  ///< trama que empezó (preamble) pero no se completó bien
#define IRETH_OBS_STRAY  4  ///< señal IR que no es inicio de trama (ruido, control remoto, restos)

/** Motivo de un IRETH_OBS_ERR */
#define IRETH_ERR_HDR_TIMEOUT      1  ///< no llegó el paquete DST/SRC
#define IRETH_ERR_LEN_TIMEOUT      2  ///< no llegó el paquete LEN/FLAGS
#define IRETH_ERR_LEN_INVALID      3  ///< LEN mayor que IRETH_MAX_PAYLOAD
#define IRETH_ERR_PAYLOAD_TIMEOUT  4  ///< faltó un paquete de payload
#define IRETH_ERR_CS_TIMEOUT       5  ///< no llegó el paquete de checksum
#define IRETH_ERR_END_INVALID      6  ///< el último paquete no tenía el marcador 0xEE
#define IRETH_ERR_CHECKSUM         7  ///< checksum incorrecto

struct IRObsEvent {
    uint8_t       kind;     ///< IRETH_OBS_*
    uint8_t       info;     ///< ERR: motivo (IRETH_ERR_*); STRAY: protocolo de IRremote
    uint8_t       pkts;     ///< ERR: paquetes recibidos después del preamble
    unsigned long startMs;  ///< inicio estimado (comienzo del preamble)
    unsigned long endMs;    ///< fin de la trama o del último paquete recibido
    IRFrame       frame;    ///< RX/TX: la trama; ERR: campos que llegaron; STRAY: payload[0..1] = addr, cmd
};

typedef void (*IRObserverFn)(const IRObsEvent& ev);
#endif

// ============================================================
=======
    uint8_t flags;                      ///< Flags de control (reservado)
    uint8_t payload[IRETH_MAX_PAYLOAD]; ///< Bytes de payload
    uint8_t checksum;                   ///< XOR checksum calculado
    bool    valid;                      ///< true si el frame fue parseado sin errores
};

// ============================================================
>>>>>>> catedra/main
// Clase principal
// ============================================================

class IREthernetClass {
public:
    // ----------------------------------------------------------
    // Inicialización
    // ----------------------------------------------------------

    /**
     * Inicializa la librería.
     * @param myAddr   Dirección de este nodo (0x1 – 0xE; 0xF = broadcast)
     * @param sendPin  Pin conectado al emisor IR
     * @param recvPin  Pin conectado al receptor IR
     */
    void begin(uint8_t myAddr, uint8_t sendPin, uint8_t recvPin);

    // ----------------------------------------------------------
    // API de alto nivel
    // ----------------------------------------------------------

    /**
     * Envía datos a un nodo destino usando CSMA/CA con reintentos.
     * Bloquea hasta recibir ACK, agotar reintentos, o broadcast sin ACK.
     * @param dst      Dirección destino (0x1–0xE o IRETH_ADDR_BROADCAST)
     * @param data     Puntero al buffer de datos a enviar
     * @param len      Longitud del buffer (máx IRETH_MAX_PAYLOAD)
<<<<<<< HEAD
     * @param moreFrags true si a continuación se envía otra trama del mismo mensaje
     * @return true si se envió correctamente (ACK recibido o broadcast)
     */
    bool send(uint8_t dst, uint8_t* data, uint8_t len, bool moreFrags = false);
=======
     * @return true si se envió correctamente (ACK recibido o broadcast)
     */
    bool send(uint8_t dst, uint8_t* data, uint8_t len);
>>>>>>> catedra/main

    /**
     * Intenta recibir una trama (no bloqueante si no hay preamble).
     * Si detecta un preamble, bloquea hasta recibir la trama completa.
     * Envía ACK automáticamente si el frame es DATA dirigido a este nodo.
     * @param frame    Estructura a llenar con la trama recibida
     * @return true si se recibió una trama válida para este nodo (o broadcast)
     */
    bool receive(IRFrame& frame);

    // ----------------------------------------------------------
    // API de bajo nivel (también útil para debugging)
    // ----------------------------------------------------------

    /**
     * Envía un ACK hacia dst referenciando el número de secuencia seq.
     * Se llama automáticamente desde receive() para DATA frames.
     */
    void sendAck(uint8_t dst, uint8_t seq);

    /**
     * Escucha el canal durante listenMs milisegundos.
     * @return true si detectó actividad IR (canal ocupado)
     */
    bool isMediumBusy(uint16_t listenMs);

    // ----------------------------------------------------------
    // Estado público
    // ----------------------------------------------------------

    uint8_t myAddress;  ///< Dirección asignada a este nodo

<<<<<<< HEAD
    /** Contadores para medir el desempeño del enlace (se ponen en cero con resetStats()) */
    struct Stats {
        uint16_t txFrames;     ///< tramas DATA emitidas (incluye reintentos y copias broadcast)
        uint16_t txRetries;    ///< retransmisiones por falta de ACK
        uint16_t txOk;         ///< send() exitosos (ACK recibido o broadcast emitido)
        uint16_t txFail;       ///< send() fallidos (sin ACK tras MAX_RETRY o canal ocupado)
        uint16_t deferrals;    ///< esperas por NAV o canal ocupado
        uint16_t rxData;       ///< tramas DATA nuevas entregadas a la aplicación
        uint16_t rxDup;        ///< tramas DATA duplicadas descartadas
        uint16_t rxErrors;     ///< tramas iniciadas (preamble) que no se completaron bien
        uint16_t rxOthers;     ///< tramas válidas dirigidas a otro nodo
    } stats;

    void resetStats() { memset(&stats, 0, sizeof(stats)); }
    void printStats();

    // ----------------------------------------------------------
    // Referencia común de tiempo (broadcast)
    // ----------------------------------------------------------

    /**
     * millis() local del fin de la primera copia del último broadcast que emitió este
     * nodo. Es la misma referencia que calculan los receptores con bcastRefMs().
     */
    unsigned long lastBcastRefMs = 0;

    /**
     * Para un broadcast recibido, millis() local en que terminó su primera copia,
     * aunque se haya recibido una copia posterior (corrige con el índice de copia).
     */
    unsigned long bcastRefMs(const IRFrame& f) const {
        return f.rxMs - (unsigned long)IRETH_FLAG_COPY(f.flags) * IRETH_BCAST_PERIOD_MS(f.len);
    }

#ifdef IRETH_OBSERVER
    /**
     * Registra una función que recibe cada evento del canal: tramas de cualquier origen y
     * destino (incluidos ACK ajenos), tramas propias, tramas rotas y señales sueltas.
     * Se llama desde adentro de la librería (también durante send()): debe ser rápida.
     */
    void setObserver(IRObserverFn fn) { _observer = fn; }
#endif

=======
>>>>>>> catedra/main
// ============================================================
// Módulo de Deduplicación (Stop-and-Wait ARQ)
// ============================================================

#define IRETH_MAX_NODES 16

class FrameDeduplicator {
public:
    uint8_t last_seq[IRETH_MAX_NODES];
    bool    has_received[IRETH_MAX_NODES];

    FrameDeduplicator() {
        reset();
    }

    void reset() {
        for (int i = 0; i < IRETH_MAX_NODES; i++) {
            last_seq[i] = 0xFF; // Valor inválido
            has_received[i] = false;
        }
    }

    bool isDuplicate(uint8_t src, uint8_t seq) {
        if (src >= IRETH_MAX_NODES) return false;
        return (has_received[src] && last_seq[src] == (seq & 0x0F));
    }

    void updateSequence(uint8_t src, uint8_t seq) {
        if (src < IRETH_MAX_NODES) {
            last_seq[src] = seq & 0x0F;
            has_received[src] = true;
        }
    }
};

private:
    uint8_t _sendPin;
    uint8_t _recvPin;
<<<<<<< HEAD
    uint8_t _seqTo[IRETH_MAX_NODES];  ///< Contador de secuencia por destino (cicla 0–15; [0xF] = broadcast)
    uint8_t _cw;    ///< Contention Window actual
    unsigned long _navUntil = 0;  ///< millis() hasta el que rige el NAV
    bool _navActive = false;
    FrameDeduplicator _deduplicator;       ///< Último SEQ unicast aceptado por origen
    FrameDeduplicator _bcastDeduplicator;  ///< Último SEQ broadcast aceptado por origen

    // Tramas recibidas mientras este nodo estaba dentro de send(); receive() las entrega primero
    IRFrame _rxQueue[IRETH_RX_QUEUE_LEN];
    uint8_t _rxHead;
    uint8_t _rxCount;
=======
    uint8_t _seq;   ///< Contador de secuencia (cicla 0–15)
    uint8_t _cw;    ///< Contention Window actual
    FrameDeduplicator _deduplicator;
>>>>>>> catedra/main

    // -- Construcción y envío de tramas --

    /**
     * Construye una IRFrame en memoria.
     */
    void buildFrame(IRFrame& f, uint8_t dst, uint8_t type,
                    uint8_t seq, const uint8_t* data, uint8_t len);

    /**
     * Serializa y envía una IRFrame como secuencia de paquetes NEC.
     * Para el emisor: detiene el receptor antes de enviar y lo reinicia después.
     */
    bool sendFrame(const IRFrame& frame);

<<<<<<< HEAD
    /**
     * Carrier sense durante DIFS. Si el canal está ocupado aplica el backoff
     * aleatorio y duplica la CW.
     * @return true si el canal estaba libre (se puede transmitir ya)
     */
    bool channelClear();

    /** Espera ms milisegundos sin dejar de recibir tramas (equivalente a delay()) */
    void listenFor(uint16_t ms);

    /** Backoff aleatorio de [0, CW) slots tras diferir por NAV o canal ocupado */
    void deferBackoff();

    /** Activa el NAV propio por IRETH_YIELD_MS al terminar un mensaje */
    void yieldChannel();

    /**
     * Envía una trama broadcast IRETH_BCAST_REPEAT veces (mismo SEQ).
     * @return true si salió al menos una copia
     */
    bool sendBroadcast(const IRFrame& frame);

=======
>>>>>>> catedra/main
    // -- Recepción --

    /**
     * Recibe un único paquete NEC y extrae addr y cmd.
     * @param addr      Salida: byte address del paquete NEC
     * @param cmd       Salida: byte command del paquete NEC
     * @param timeoutMs Tiempo máximo de espera en ms (0 = no bloquear)
     * @return true si se recibió un paquete válido
     */
    bool recvNECPacket(uint8_t& addr, uint8_t& cmd, uint16_t timeoutMs);

    /**
     * Recibe el cuerpo de una trama DESPUÉS de que el preamble ya fue detectado.
     * @param frame      Estructura a llenar
     * @param timeoutMs  Timeout para cada paquete interno del frame
     * @return true si el frame es válido (checksum OK)
     */
    bool receiveFrameBody(IRFrame& frame, uint16_t timeoutMs);

    /**
     * Espera un ACK de un nodo específico con el número de secuencia indicado.
<<<<<<< HEAD
     * Las tramas DATA que lleguen mientras tanto se aceptan y se encolan.
     * @param from  Nodo del que se espera el ACK (destino de la trama enviada)
     * @return true si llegó el ACK esperado dentro del timeout
     */
    bool waitForAck(uint8_t from, uint8_t seq, uint16_t timeoutMs);

    /**
     * Procesa una trama válida recién recibida: filtra por dirección, envía ACK
     * si es DATA unicast y descarta duplicados (unicast y broadcast por separado).
     * @return true si la trama debe entregarse a la aplicación
     */
    bool acceptFrame(IRFrame& frame);

    /**
     * Recibe y procesa una trama detectada mientras este nodo estaba en send()
     * (escuchando el canal o esperando un ACK), para no perderla.
     */
    void handleFrameDuringSend(IRFrame& frame);

    bool dequeueFrame(IRFrame& frame);

    // -- Checksum --
    uint8_t computeChecksum(const IRFrame& f);

    unsigned long _lastTxEndMs = 0;  ///< millis() al terminar el último paquete emitido

#ifdef IRETH_OBSERVER
    IRObserverFn _observer = nullptr;
    void notify(uint8_t kind, uint8_t info, uint8_t pkts, unsigned long startMs,
                const IRFrame* frame);
    void notifyStray(uint8_t proto, uint8_t addr, uint8_t cmd);
#endif
=======
     * @return true si llegó el ACK esperado dentro del timeout
     */
    bool waitForAck(uint8_t seq, uint16_t timeoutMs);

    // -- Checksum --
    uint8_t computeChecksum(const IRFrame& f);
>>>>>>> catedra/main
};

/** Instancia global (estilo Arduino, similar a Serial, Wire, etc.) */
extern IREthernetClass IREthernet;
<<<<<<< HEAD

#if defined(ESP32)
/** Destino del registro de la librería (por defecto &Serial). Solo afecta la salida de texto. */
extern Print* IREthernetLogOut;
#endif
=======
>>>>>>> catedra/main
