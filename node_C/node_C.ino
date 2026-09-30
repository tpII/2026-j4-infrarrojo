/**
 * node_C.ino — Nodo 0x3 (ESP32 Wemos D1 R32)
 *
 * Idéntico a node_A / node_B excepto:
 *   - MY_ADDR = 0x3
 *   - Pines configurados para ESP32 (GPIO16 RX, GPIO17 TX)
 *   - VCC/GND de los módulos IR van a los pines físicos 5V y GND del Wemos
 *     (no pines GPIO: el ESP32 solo da ~12 mA por pin)
 *
 * Ver node_A.ino para la documentación completa.
 *
 * Proyecto: TdP2 2026 — IREthernet
 */

#include <IREthernet.h>

// ============================================================
// Pines — ESP32 Wemos D1 R32
// VCC y GND de los módulos IR van a los pines FÍSICOS 5V y GND del board.
// ============================================================
#define IR_RECV_PIN  16   // GPIO16 (RX2)
#define IR_SEND_PIN  17   // GPIO17 (TX2)

// No hay pines VCC/GND simulados en el ESP32: usar rieles físicos
#define SETUP_SIMULATED_POWER()  // noop

// ============================================================
#define MY_ADDR  0x3
// ============================================================

#define APP_PING  0x01
#define APP_PONG  0x02
#define APP_DATA  0x03

static uint8_t txCounter = 0;
static uint8_t rxCount   = 0;

void printMenu() {
    Serial.println(F(""));
    Serial.println(F("=== IREthernet Nodo 0x3 (ESP32) ==="));
    Serial.println(F("  B → broadcast"));
    Serial.println(F("  1 → unicast a 0x1"));
    Serial.println(F("  2 → unicast a 0x2"));
    Serial.println(F("  A → ráfaga (fuerza colisiones)"));
    Serial.println(F("  ? → este menú"));
    Serial.println(F("===================================="));
}

bool sendData(uint8_t dst) {
    uint8_t payload[2] = { APP_DATA, txCounter++ };

    Serial.print(F("[APP] TX → dst=0x"));
    Serial.print(dst, HEX);
    Serial.print(F(" contador="));
    Serial.println(payload[1]);

    bool ok = IREthernet.send(dst, payload, 2);
    if (!ok) Serial.println(F("[APP] !! TX fallida"));
    return ok;
}

void handlePing(uint8_t srcAddr) {
    Serial.print(F("[APP] PING de 0x"));
    Serial.println(srcAddr, HEX);
    uint8_t payload[1] = { APP_PONG };
    delay(50);
    IREthernet.send(srcAddr, payload, 1);
}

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

    if (frame.len >= 1 && frame.payload[0] == APP_PING) {
        handlePing(frame.src);
    }
}

void setup() {
    Serial.begin(115200);
    delay(500);

    Serial.println(F("===================================="));
    Serial.println(F("  IREthernet — Nodo 0x3 (ESP32)     "));
    Serial.println(F("===================================="));

    SETUP_SIMULATED_POWER();
    IREthernet.begin(MY_ADDR, IR_SEND_PIN, IR_RECV_PIN);

    printMenu();
}

void loop() {
    IRFrame frame;
    if (IREthernet.receive(frame)) {
        if (frame.type == IRETH_TYPE_DATA) {
            handleFrame(frame);
        }
    }

    if (Serial.available()) {
        char c = (char)Serial.read();
        switch (c) {
            case 'B': case 'b': sendData(IRETH_ADDR_BROADCAST); break;
            case '1':           sendData(0x1);                  break;
            case '2':           sendData(0x2);                  break;
            case '3':           sendData(0x3);                  break;
            case 'A': case 'a':
                sendData(IRETH_ADDR_BROADCAST);
                sendData(0x1);
                sendData(0x2);
                break;
            case '?': printMenu(); break;
            default:
                if (c > 32) {
                    Serial.print(F("[APP] '"));
                    Serial.print(c);
                    Serial.println(F("' desconocido. Usa '?'"));
                }
                break;
        }
    }
}
