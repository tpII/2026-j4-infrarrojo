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

// Buffer de lectura por Serial
static String   serialLineBuf = "";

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
    void   begin(unsigned long baud) { Serial0.begin(baud); }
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

private:
    char     _line[LOG_LINE_MAX];
    uint16_t _len = 0;
    uint32_t _ms  = 0;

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

/**
 * Prueba automática: envía n mensajes (string custom o contador) a dst y resume
 * entregas, tiempo y goodput. Entre mensajes sigue atendiendo la recepción.
 */
void runTest(uint8_t dst, uint16_t n) {
    uint16_t msgBytes = customMessage.length() > 0 ? customMessage.length() : 1;
    resetAppStats();
    Serial.print(F("[TEST] inicio dst=0x"));
    Serial.print(dst, HEX);
    Serial.print(F(" n="));
    Serial.print(n);
    Serial.print(F(" bytes/msg="));
    Serial.println(msgBytes);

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
        // Formato: T <d> <n>, con d = 1/2/3/B
        if (cmd.length() < 5 || cmd.charAt(1) != ' ' || cmd.charAt(3) != ' ') {
            Serial.println(F("[APP] Uso: T <d> <n>  (ej: T 2 20, T B 10)"));
            return;
        }
        char d = cmd.charAt(2);
        uint8_t dst = (d == 'B' || d == 'b') ? IRETH_ADDR_BROADCAST : (uint8_t)(d - '0');
        long n = cmd.substring(4).toInt();
        if (n <= 0 || (dst != IRETH_ADDR_BROADCAST && (dst < 1 || dst > 3))) {
            Serial.println(F("[APP] Uso: T <d> <n>  (ej: T 2 20, T B 10)"));
            return;
        }
        runTest(dst, (uint16_t)n);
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
    char buf[LOG_LINE_MAX];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (len < 0) return;
    if (len >= (int)sizeof(buf)) len = sizeof(buf) - 1;
    Serial0.println(buf);
    logPush(millis(), buf, len);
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
