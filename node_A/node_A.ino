/**
 * node_A.ino — Nodo 0x1 (Arduino o ESP32, según lo que tengas)
 *
 * Nodo genérico de la red IREthernet.
 * Todos los nodos son funcionalmente idénticos: emiten y reciben.
 * La única diferencia entre ellos es MY_ADDR.
 *
<<<<<<< HEAD
 * Pines (Arduino Uno/Nano), ver docs/hardware.md:
 *   D3  → señal TX IR (emisor, OC2B)
=======
 * Pines (Arduino Uno/Nano):
 *   D3  → señal TX IR (emisor)
>>>>>>> catedra/main
 *   D4  → VCC simulado módulo TX  (OUTPUT HIGH)
 *   D5  → GND simulado módulo TX  (OUTPUT LOW)
 *   D8  → señal RX IR (receptor)
 *   D9  → VCC simulado módulo RX  (OUTPUT HIGH)
 *   D10 → GND simulado módulo RX  (OUTPUT LOW)
 *
<<<<<<< HEAD
 * En la ESP32 se usa node_C.ino, que tiene su propio bloque de pines.
=======
 * Pines (ESP32 Wemos D1 R32) — si lo usás como nodo A:
 *   IO17 → señal TX IR (DAT)
 *   IO25 → VCC simulado módulo TX (OUTPUT HIGH)
 *   IO26 → GND simulado módulo TX (OUTPUT LOW)
 *   IO16 → señal RX IR (OUT)
 *   IO27 → VCC simulado módulo RX (OUTPUT HIGH)
 *   IO14 → GND simulado módulo RX (OUTPUT LOW)
>>>>>>> catedra/main
 *
 * Comandos Serial Monitor (115200 baud):
 *   B           → broadcast a todos los nodos
 *   2           → enviar frame a nodo 0x2
 *   3           → enviar frame a nodo 0x3
 *   1           → enviar frame a nodo 0x1 (loopback, para test)
 *   A           → enviar ráfaga: broadcast + unicast a 0x2 y 0x3
 *                 (fuerza colisiones si los otros nodos también transmiten)
<<<<<<< HEAD
 *   M <txt> / C → cargar un string / volver al modo contador
 *   T <d> <n>   → prueba: n mensajes a d (1/2/3/B); X aborta
 *   P <d> <n>   → armar la prueba sin arrancar: arranca con un GO
 *   G [s]       → emitir GO: las pruebas armadas de todos los nodos arrancan en s segundos
 *   X           → desarmar la prueba armada
 *   S / R       → mostrar / poner en cero los contadores
 *   ?           → mostrar menú
 *
 * El formato de todo lo que se imprime está en docs/interfaz_serie.md.
 *
=======
 *   ?           → mostrar menú
 *
>>>>>>> catedra/main
 * Proyecto: TdP2 2026 — IREthernet
 */

#include <IREthernet.h>

// ============================================================
// SELECCIONAR PLATAFORMA: descomentar la correcta
// ============================================================

// -- Arduino Uno / Nano --
#define IR_SEND_PIN   3    // S (Señal TX por hardware)
#define TX_VCC_PIN    4    // Medio (VCC - HIGH)
#define TX_GND_PIN    5    // - (GND - LOW)

#define IR_RECV_PIN   8    // Y (Señal RX)
#define RX_VCC_PIN    9    // R (VCC - HIGH)
#define RX_GND_PIN    10   // G (GND - LOW)

#define SETUP_SIMULATED_POWER() \
    do { \
        pinMode(TX_VCC_PIN, OUTPUT); digitalWrite(TX_VCC_PIN, HIGH); \
        pinMode(TX_GND_PIN, OUTPUT); digitalWrite(TX_GND_PIN, LOW);  \
        pinMode(RX_VCC_PIN, OUTPUT); digitalWrite(RX_VCC_PIN, HIGH); \
        pinMode(RX_GND_PIN, OUTPUT); digitalWrite(RX_GND_PIN, LOW);  \
    } while(0)

// -- ESP32 Wemos D1 R32 --
// (descomentar y comentar el bloque Arduino si usás ESP32 acá)
// #define IR_RECV_PIN   16
// #define IR_SEND_PIN   17
// #define SETUP_SIMULATED_POWER()   // noop: VCC/GND van a pines físicos del board

// ============================================================
// Dirección de ESTE nodo — cambiar por 0x2 o 0x3 en los otros sketches
// ============================================================
#define MY_ADDR  0x1

// ============================================================
// Payload de aplicación (PoC de protocolo — sin lógica de negocio)
// ============================================================

// ============================================================
// Tipos de mensaje de la capa de aplicación (van en payload[0])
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
static char    rxMsgBuffer[MAX_MSG_BUF];
static uint16_t rxMsgLen = 0;
>>>>>>> catedra/main

// Buffer de lectura por Serial
static String  serialLineBuf = "";

// ============================================================
// Helpers de visualización y menú
// ============================================================

void printMenu() {
    Serial.println(F(""));
    Serial.println(F("=== IREthernet Nodo 0x1 ==="));
    Serial.println(F("  B       → broadcast"));
    Serial.println(F("  2       → unicast a 0x2"));
    Serial.println(F("  3       → unicast a 0x3"));
    Serial.println(F("  A       → ráfaga (fuerza colisiones)"));
    Serial.println(F("  M <txt> → setear mensaje (ej: M HOLA MUNDO)"));
    Serial.println(F("  C       → borrar mensaje (vuelve a contador)"));
<<<<<<< HEAD
    Serial.println(F("  T <d> <n> → prueba: n mensajes a d (1/2/3/B), X aborta"));
    Serial.println(F("  P <d> <n> → armar prueba (arranca con un GO), X desarma"));
    Serial.println(F("  G [s]   → GO: arranque coordinado en s seg (3-60, def 3)"));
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
    Serial.println(F("==========================="));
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

    if (firstChar == 'S' || firstChar == 's') {
        printAppStats();
        return;
    }

    if (firstChar == 'R' || firstChar == 'r') {
        resetAppStats();
        Serial.println(F("[APP] Estadísticas reseteadas"));
        return;
    }

=======
>>>>>>> catedra/main
    if (firstChar == 'B' || firstChar == 'b') {
        Serial.println(F("[APP] Enviando BROADCAST..."));
        sendMessage(IRETH_ADDR_BROADCAST);
    } else if (firstChar == '2') {
        Serial.println(F("[APP] Enviando a nodo 0x2..."));
        sendMessage(0x2);
    } else if (firstChar == '3') {
        Serial.println(F("[APP] Enviando a nodo 0x3..."));
        sendMessage(0x3);
    } else if (firstChar == '1') {
        Serial.println(F("[APP] Enviando a nodo 0x1 (loopback)..."));
        sendMessage(0x1);
    } else if (firstChar == 'A' || firstChar == 'a') {
        Serial.println(F("[APP] Rafaga: broadcast + 0x2 + 0x3"));
        sendMessage(IRETH_ADDR_BROADCAST);
        sendMessage(0x2);
        sendMessage(0x3);
    } else if (firstChar == '?') {
        printMenu();
    } else {
        Serial.print(F("[APP] Comando desconocido: '"));
        Serial.print(cmd);
        Serial.println(F("'. Usa '?' para ayuda."));
    }
}

// ============================================================
// Setup
// ============================================================

void setup() {
    Serial.begin(115200);
    while (!Serial) {}

    Serial.println(F("============================"));
    Serial.println(F("  IREthernet — Nodo 0x1     "));
    Serial.println(F("============================"));

    SETUP_SIMULATED_POWER();
    IREthernet.begin(MY_ADDR, IR_SEND_PIN, IR_RECV_PIN);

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
