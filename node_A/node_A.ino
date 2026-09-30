/**
 * node_A.ino — Nodo 0x1 (Arduino o ESP32, según lo que tengas)
 *
 * Nodo genérico de la red IREthernet.
 * Todos los nodos son funcionalmente idénticos: emiten y reciben.
 * La única diferencia entre ellos es MY_ADDR.
 *
 * Pines (Arduino Uno/Nano):
 *   D2  → señal RX IR (receptor)
 *   D3  → GND simulado módulo RX  (OUTPUT LOW)
 *   D4  → VCC simulado módulo RX  (OUTPUT HIGH)
 *   D11 → señal TX IR (emisor)
 *   D12 → GND simulado módulo TX  (OUTPUT LOW)
 *   D13 → VCC simulado módulo TX  (OUTPUT HIGH)
 *
 * Pines (ESP32 Wemos D1 R32) — si lo usás como nodo A:
 *   GPIO16 → señal RX IR
 *   GPIO17 → señal TX IR
 *   VCC/GND de los módulos van a los pines físicos 5V y GND del board.
 *   Descomentar la sección ESP32 en el bloque de pines abajo.
 *
 * Comandos Serial Monitor (115200 baud):
 *   B           → broadcast a todos los nodos
 *   2           → enviar frame a nodo 0x2
 *   3           → enviar frame a nodo 0x3
 *   1           → enviar frame a nodo 0x1 (loopback, para test)
 *   A           → enviar ráfaga: broadcast + unicast a 0x2 y 0x3
 *                 (fuerza colisiones si los otros nodos también transmiten)
 *   ?           → mostrar menú
 *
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

// Tipos de mensaje de la capa de aplicación (van en payload[0])
#define APP_PING      0x01  ///< "estoy vivo"
#define APP_PONG      0x02  ///< respuesta a PING
#define APP_DATA      0x03  ///< datos genéricos (payload[1] = contador)

// ============================================================
// Estado
// ============================================================

static uint8_t txCounter = 0;          ///< contador de transmisiones
static uint8_t rxCount   = 0;          ///< frames recibidos válidos

// ============================================================
// Helpers
// ============================================================

void printMenu() {
    Serial.println(F(""));
    Serial.println(F("=== IREthernet Nodo 0x1 ==="));
    Serial.println(F("  B → broadcast"));
    Serial.println(F("  2 → unicast a 0x2"));
    Serial.println(F("  3 → unicast a 0x3"));
    Serial.println(F("  A → ráfaga (fuerza colisiones)"));
    Serial.println(F("  ? → este menú"));
    Serial.println(F("==========================="));
}

/**
 * Construye y envía un frame DATA con un contador de 1 byte.
 * Devuelve true si fue exitoso (ACK recibido o broadcast).
 */
bool sendData(uint8_t dst) {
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
void handlePing(uint8_t srcAddr, uint8_t seq) {
    (void)seq; // el ACK ya lo mandó la librería automáticamente
    Serial.print(F("[APP] PING de 0x"));
    Serial.println(srcAddr, HEX);

    uint8_t payload[1] = { APP_PONG };
    delay(50);
    IREthernet.send(srcAddr, payload, 1);
}

/**
 * Procesa un frame recibido.
 * ACK ya fue enviado automáticamente por IREthernet.receive().
 */
void handleFrame(const IRFrame& frame) {
    rxCount++;

    Serial.print(F("[APP] RX ← src=0x"));
    Serial.print(frame.src, HEX);
    Serial.print(F(" seq="));
    Serial.print(frame.seq);
    Serial.print(F(" len="));
    Serial.print(frame.len);

    if (frame.len > 0) {
        Serial.print(F(" cmd=0x"));
        Serial.print(frame.payload[0], HEX);
        if (frame.len > 1) {
            Serial.print(F(" data=0x"));
            Serial.print(frame.payload[1], HEX);
        }
    }
    Serial.println();

    // Responder a PINGs
    if (frame.len >= 1 && frame.payload[0] == APP_PING) {
        handlePing(frame.src, frame.seq);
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

    // Alimentación simulada de los módulos IR via GPIO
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
        // DATA frames: ACK ya enviado automáticamente por la librería
        if (frame.type == IRETH_TYPE_DATA) {
            handleFrame(frame);
        }
    }

    // --- Comandos por Serial ---
    if (Serial.available()) {
        char c = (char)Serial.read();
        switch (c) {
            case 'B': case 'b':
                Serial.println(F("[APP] Enviando BROADCAST..."));
                sendData(IRETH_ADDR_BROADCAST);
                break;
            case '2':
                Serial.println(F("[APP] Enviando a nodo 0x2..."));
                sendData(0x2);
                break;
            case '3':
                Serial.println(F("[APP] Enviando a nodo 0x3..."));
                sendData(0x3);
                break;
            case '1':
                Serial.println(F("[APP] Enviando a nodo 0x1 (loopback)..."));
                sendData(0x1);
                break;
            case 'A': case 'a':
                Serial.println(F("[APP] Rafaga: broadcast + 0x2 + 0x3"));
                sendData(IRETH_ADDR_BROADCAST);
                sendData(0x2);
                sendData(0x3);
                break;
            case '?':
                printMenu();
                break;
            default:
                if (c > 32) {
                    Serial.print(F("[APP] Comando '"));
                    Serial.print(c);
                    Serial.println(F("' desconocido. Usa '?'"));
                }
                break;
        }
    }
}
