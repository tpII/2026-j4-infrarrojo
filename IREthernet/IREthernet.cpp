/**
 * IREthernet.cpp
 * 
 * Implementación del protocolo CSMA/CA sobre IR NEC.
 * Ver IREthernet.h y docs/protocol.md para la especificación.
 * 
 * Proyecto: TdP2 2026 — IREthernet
 */

#include "IREthernet.h"

#define SEND_NEC
#include <IRremote.hpp>

<<<<<<< HEAD
#if defined(ESP32)
// Salida del registro de la librería. En la ESP32 la aplicación la desvía para copiar
// el log a la terminal web; en los Uno se usa Serial directo (binario sin cambios).
Print* IREthernetLogOut = &Serial;
#undef Serial
#define Serial (*IREthernetLogOut)
#endif

// Avisos al observador del canal: en los Uno no existen y no ocupan memoria
#ifdef IRETH_OBSERVER
#define IRETH_NOTIFY(...)        notify(__VA_ARGS__)
#define IRETH_NOTIFY_STRAY(...)  notifyStray(__VA_ARGS__)
#else
#define IRETH_NOTIFY(...)
#define IRETH_NOTIFY_STRAY(...)
#endif

=======
>>>>>>> catedra/main
// Instancia global
IREthernetClass IREthernet;

// ============================================================
// Inicialización
// ============================================================

void IREthernetClass::begin(uint8_t myAddr, uint8_t sendPin, uint8_t recvPin) {
    myAddress = myAddr & 0xF;
    _sendPin  = sendPin;
    _recvPin  = recvPin;
<<<<<<< HEAD
    _cw       = IRETH_CW_MIN;
    _deduplicator.reset();
    resetStats();
    _bcastDeduplicator.reset();
    _rxHead   = 0;
    _rxCount  = 0;
=======
    _seq      = 0;
    _cw       = IRETH_CW_MIN;
    _deduplicator.reset();
>>>>>>> catedra/main

    IrSender.begin(sendPin, DISABLE_LED_FEEDBACK);
    IrReceiver.begin(recvPin, ENABLE_LED_FEEDBACK);

    // Seed del generador de números aleatorios para el backoff
    // Usamos el pin analógico A0 (ruido de ADC como entropía)
    randomSeed(analogRead(A0) + myAddr * 137);

<<<<<<< HEAD
    // SEQ inicial aleatorio: si este nodo se reinicia, evita que su primera trama
    // repita el último SEQ que el receptor tiene registrado (falso duplicado)
    for (uint8_t i = 0; i < IRETH_MAX_NODES; i++) {
        _seqTo[i] = (uint8_t)random(0, 16);
    }

=======
>>>>>>> catedra/main
    Serial.print(F("[IRETH] Iniciado. addr=0x"));
    Serial.print(myAddress, HEX);
    Serial.print(F(" sendPin="));
    Serial.print(sendPin);
    Serial.print(F(" recvPin="));
    Serial.println(recvPin);
}

// ============================================================
// Checksum
// ============================================================

uint8_t IREthernetClass::computeChecksum(const IRFrame& f) {
    uint8_t cs = f.dst ^ f.src ^ f.type ^ f.seq ^ f.len ^ f.flags;
    for (uint8_t i = 0; i < f.len; i++) {
        cs ^= f.payload[i];
    }
    return cs;
}

// ============================================================
// Detección de medio ocupado
// ============================================================

bool IREthernetClass::isMediumBusy(uint16_t listenMs) {
    unsigned long start = millis();
    while (millis() - start < listenMs) {
        if (IrReceiver.decode()) {
<<<<<<< HEAD
            uint32_t raw        = IrReceiver.decodedIRData.decodedRawData;
            decode_type_t proto = IrReceiver.decodedIRData.protocol;
            uint8_t  addr       = (uint8_t)(IrReceiver.decodedIRData.address & 0xFF);
            uint8_t  cmd        = (uint8_t)(IrReceiver.decodedIRData.command  & 0xFF);
            IrReceiver.resume();
            if (raw != 0) {
                // Cualquier señal IR válida indica que el medio está ocupado.
                // Si es el inicio de una trama IREthernet se recibe igual: puede ser
                // para este nodo (o broadcast) y de lo contrario se perdería.
                if ((proto == NEC || proto == ONKYO) &&
                    addr == IRETH_PREAMBLE_ADDR && cmd == IRETH_PREAMBLE_CMD) {
                    IRFrame frame;
                    if (receiveFrameBody(frame, IRETH_PKT_TIMEOUT_MS)) {
                        handleFrameDuringSend(frame);
                    }
                } else {
                    IRETH_NOTIFY_STRAY(proto, addr, cmd);
                }
=======
            uint32_t raw = IrReceiver.decodedIRData.decodedRawData;
            IrReceiver.resume();
            if (raw != 0) {
                // Cualquier señal IR válida indica que el medio está ocupado
>>>>>>> catedra/main
                return true;
            }
        }
    }
    return false; // silencio durante listenMs → canal libre
}

// ============================================================
// Construcción de trama
// ============================================================

void IREthernetClass::buildFrame(IRFrame& f, uint8_t dst, uint8_t type,
                                  uint8_t seq, const uint8_t* data, uint8_t len) {
    f.dst   = dst & 0xF;
    f.src   = myAddress & 0xF;
    f.type  = type & 0xF;
    f.seq   = seq & 0xF;
    f.len   = (len > IRETH_MAX_PAYLOAD) ? IRETH_MAX_PAYLOAD : len;
    f.flags = 0x00;
    f.valid = true;

    for (uint8_t i = 0; i < f.len; i++) {
        f.payload[i] = (data != nullptr) ? data[i] : 0x00;
    }

    f.checksum = computeChecksum(f);
}

// ============================================================
// Envío de trama (serialización NEC)
// ============================================================

bool IREthernetClass::sendFrame(const IRFrame& frame) {
    // Detener receptor para evitar autorecepción durante el envío
    IrReceiver.stop();
    delay(IRETH_INTER_PKT_MS);
<<<<<<< HEAD
#ifdef IRETH_OBSERVER
    // Inicio del preamble, como en las tramas recibidas (sin la pausa previa, en la que
    // el canal todavía está libre)
    unsigned long startMs = millis();
#endif
=======
>>>>>>> catedra/main

    // Paquete 0: PREAMBLE (0xAA / 0x55)
    IrSender.sendNEC(IRETH_PREAMBLE_ADDR, IRETH_PREAMBLE_CMD, 0);
    delay(IRETH_INTER_PKT_MS);

    // Paquete 1: DST|SRC (addr), TYPE|SEQ (cmd)
    uint8_t addr1 = (uint8_t)((frame.dst << 4) | (frame.src & 0x0F));
    uint8_t cmd1  = (uint8_t)((frame.type << 4) | (frame.seq & 0x0F));
    IrSender.sendNEC(addr1, cmd1, 0);
    delay(IRETH_INTER_PKT_MS);

    // Paquete 2: LEN (addr), FLAGS (cmd)
    IrSender.sendNEC(frame.len, frame.flags, 0);
    delay(IRETH_INTER_PKT_MS);

    // Paquetes de payload (2 bytes por paquete NEC)
    uint8_t i = 0;
    while (i < frame.len) {
        uint8_t b0 = frame.payload[i++];
        uint8_t b1 = (i < frame.len) ? frame.payload[i++] : 0x00;
        IrSender.sendNEC(b0, b1, 0);
        delay(IRETH_INTER_PKT_MS);
    }

    // Último paquete: CHECKSUM (addr), END=0xEE (cmd)
    IrSender.sendNEC(frame.checksum, IRETH_END_CMD, 0);
<<<<<<< HEAD
    _lastTxEndMs = millis();
=======
>>>>>>> catedra/main

    // Reiniciar y limpiar el receptor para escuchar inmediatamente
    delay(20);
    IrReceiver.start();
    IrReceiver.resume();

<<<<<<< HEAD
    IRETH_NOTIFY(IRETH_OBS_TX, 0, 0, startMs, &frame);
=======
>>>>>>> catedra/main
    return true;
}

// ============================================================
// Recepción de un paquete NEC
// ============================================================

bool IREthernetClass::recvNECPacket(uint8_t& addr, uint8_t& cmd, uint16_t timeoutMs) {
    unsigned long start = millis();
    do {
        if (IrReceiver.decode()) {
            uint32_t raw      = IrReceiver.decodedIRData.decodedRawData;
            decode_type_t proto = IrReceiver.decodedIRData.protocol;

            if (raw != 0 && (proto == NEC || proto == ONKYO)) {
                addr = (uint8_t)(IrReceiver.decodedIRData.address & 0xFF);
                cmd  = (uint8_t)(IrReceiver.decodedIRData.command  & 0xFF);
                IrReceiver.resume();
                return true;
            }
            IrReceiver.resume();
        }
    } while (millis() - start < timeoutMs);

    return false;
}

// ============================================================
// Recepción del cuerpo de trama (después del preamble)
// ============================================================

bool IREthernetClass::receiveFrameBody(IRFrame& frame, uint16_t timeoutMs) {
    uint8_t addr, cmd;
<<<<<<< HEAD
#ifdef IRETH_OBSERVER
    unsigned long startMs = millis() - IRETH_NEC_PKT_MS;  // el preamble acaba de terminar
#endif
=======
>>>>>>> catedra/main

    // Paquete 1: DST|SRC, TYPE|SEQ
    if (!recvNECPacket(addr, cmd, timeoutMs)) {
        Serial.println(F("[IRETH] Timeout esperando addr/type pkt"));
<<<<<<< HEAD
        stats.rxErrors++;
        IRETH_NOTIFY(IRETH_OBS_ERR, IRETH_ERR_HDR_TIMEOUT, 0, startMs, &frame);
=======
>>>>>>> catedra/main
        return false;
    }
    frame.dst  = (addr >> 4) & 0x0F;
    frame.src  = addr & 0x0F;
    frame.type = (cmd >> 4) & 0x0F;
    frame.seq  = cmd & 0x0F;

    // Paquete 2: LEN, FLAGS
    if (!recvNECPacket(addr, cmd, timeoutMs)) {
        Serial.println(F("[IRETH] Timeout esperando len/flags pkt"));
<<<<<<< HEAD
        stats.rxErrors++;
        IRETH_NOTIFY(IRETH_OBS_ERR, IRETH_ERR_LEN_TIMEOUT, 1, startMs, &frame);
=======
>>>>>>> catedra/main
        return false;
    }
    frame.len   = addr;
    frame.flags = cmd;

    // Sanity check de longitud
    if (frame.len > IRETH_MAX_PAYLOAD) {
        Serial.print(F("[IRETH] LEN invalido: "));
        Serial.println(frame.len);
        frame.valid = false;
<<<<<<< HEAD
        stats.rxErrors++;
        IRETH_NOTIFY(IRETH_OBS_ERR, IRETH_ERR_LEN_INVALID, 2, startMs, &frame);
=======
>>>>>>> catedra/main
        return false;
    }

    // Paquetes de payload (2 bytes por paquete)
    uint8_t i = 0;
    while (i < frame.len) {
        if (!recvNECPacket(addr, cmd, timeoutMs)) {
            Serial.println(F("[IRETH] Timeout en payload pkt"));
<<<<<<< HEAD
            stats.rxErrors++;
            IRETH_NOTIFY(IRETH_OBS_ERR, IRETH_ERR_PAYLOAD_TIMEOUT, 2 + i / 2, startMs, &frame);
=======
>>>>>>> catedra/main
            return false;
        }
        frame.payload[i++] = addr;
        if (i < frame.len) {
            frame.payload[i++] = cmd;
        }
    }

    // Último paquete: CHECKSUM, END (debe ser 0xEE)
    if (!recvNECPacket(addr, cmd, timeoutMs)) {
        Serial.println(F("[IRETH] Timeout esperando checksum pkt"));
<<<<<<< HEAD
        stats.rxErrors++;
        IRETH_NOTIFY(IRETH_OBS_ERR, IRETH_ERR_CS_TIMEOUT, 2 + (frame.len + 1) / 2, startMs, &frame);
=======
>>>>>>> catedra/main
        return false;
    }
    if (cmd != IRETH_END_CMD) {
        Serial.print(F("[IRETH] END marker invalido: 0x"));
        Serial.println(cmd, HEX);
        frame.valid = false;
<<<<<<< HEAD
        stats.rxErrors++;
        IRETH_NOTIFY(IRETH_OBS_ERR, IRETH_ERR_END_INVALID, IRETH_FRAME_PKTS(frame.len) - 1, startMs, &frame);
=======
>>>>>>> catedra/main
        return false;
    }

    uint8_t receivedCs = addr;
    frame.checksum = computeChecksum(frame);

    if (receivedCs != frame.checksum) {
        Serial.print(F("[IRETH] Checksum error! recibido=0x"));
        Serial.print(receivedCs, HEX);
        Serial.print(F(" calculado=0x"));
        Serial.println(frame.checksum, HEX);
        frame.valid = false;
<<<<<<< HEAD
        stats.rxErrors++;
        IRETH_NOTIFY(IRETH_OBS_ERR, IRETH_ERR_CHECKSUM, IRETH_FRAME_PKTS(frame.len) - 1, startMs, &frame);
=======
>>>>>>> catedra/main
        return false;
    }

    frame.valid = true;
<<<<<<< HEAD
    frame.rxMs  = millis();
    IRETH_NOTIFY(IRETH_OBS_RX, 0, IRETH_FRAME_PKTS(frame.len) - 1, startMs, &frame);
=======
>>>>>>> catedra/main
    return true;
}

// ============================================================
// receive() — punto de entrada en el loop del sketch
// ============================================================

bool IREthernetClass::receive(IRFrame& frame) {
<<<<<<< HEAD
    // Primero entregar las tramas que llegaron mientras este nodo transmitía
    if (dequeueFrame(frame)) {
        return true;
    }

=======
>>>>>>> catedra/main
    // Verificar si hay un paquete NEC disponible (no bloquea)
    if (!IrReceiver.decode()) {
        return false;
    }

    uint32_t raw      = IrReceiver.decodedIRData.decodedRawData;
    decode_type_t proto = IrReceiver.decodedIRData.protocol;
    uint8_t  addr     = (uint8_t)(IrReceiver.decodedIRData.address & 0xFF);
    uint8_t  cmd      = (uint8_t)(IrReceiver.decodedIRData.command  & 0xFF);

    Serial.print(F("[DEBUG RX] proto="));
    Serial.print((int)proto);
    Serial.print(F(" raw=0x"));
    Serial.print(raw, HEX);
    Serial.print(F(" addr=0x"));
    Serial.print(addr, HEX);
    Serial.print(F(" cmd=0x"));
    Serial.println(cmd, HEX);

    IrReceiver.resume();

    // Descartar paquetes que no sean NEC/ONKYO válidos o que no sean nuestro preamble
<<<<<<< HEAD
    if (raw == 0) {
        return false;
    }
    if (proto != NEC && proto != ONKYO) {
        IRETH_NOTIFY_STRAY(proto, addr, cmd);
        return false;
    }
    if (addr != IRETH_PREAMBLE_ADDR || cmd != IRETH_PREAMBLE_CMD) {
        IRETH_NOTIFY_STRAY(proto, addr, cmd);
=======
    if (raw == 0 || (proto != NEC && proto != ONKYO)) {
        return false;
    }
    if (addr != IRETH_PREAMBLE_ADDR || cmd != IRETH_PREAMBLE_CMD) {
>>>>>>> catedra/main
        return false;
    }

    // Preamble detectado: recibir el resto de la trama (bloqueante, con timeout)
<<<<<<< HEAD
    if (!receiveFrameBody(frame, IRETH_PKT_TIMEOUT_MS)) {
        return false;
    }

    return acceptFrame(frame);
}

// ============================================================
// Aceptación de tramas (filtro de dirección, ACK y deduplicación)
// ============================================================

bool IREthernetClass::acceptFrame(IRFrame& frame) {
=======
    if (!receiveFrameBody(frame, 1000)) {
        return false;
    }

>>>>>>> catedra/main
    // Filtrar frames no dirigidos a este nodo (excepto broadcast)
    if (frame.dst != myAddress && frame.dst != IRETH_ADDR_BROADCAST) {
        // Frame válido pero para otro nodo — lo descartamos silenciosamente
        // (útil para modo promiscuo: podría loguear aquí en vez de descartar)
        Serial.print(F("[IRETH] Frame para otro nodo (dst=0x"));
        Serial.print(frame.dst, HEX);
        Serial.println(F("), ignorando"));
<<<<<<< HEAD
        stats.rxOthers++;

        // DATA unicast ajeno: el destino va a responder con un ACK, no transmitir encima
        if (frame.type == IRETH_TYPE_DATA) {
            _navUntil  = millis() + ((frame.flags & IRETH_FLAG_MORE) ? IRETH_NAV_MORE_MS
                                                                     : IRETH_NAV_MS);
            _navActive = true;
        }
=======
>>>>>>> catedra/main
        return false;
    }

    // Log
    Serial.print(F("[IRETH] Frame recibido: src=0x"));
    Serial.print(frame.src, HEX);
    Serial.print(F(" dst=0x"));
    Serial.print(frame.dst, HEX);
    Serial.print(F(" type="));
    Serial.print(frame.type);
    Serial.print(F(" seq="));
    Serial.print(frame.seq);
    Serial.print(F(" len="));
    Serial.println(frame.len);

<<<<<<< HEAD
    if (frame.type == IRETH_TYPE_DATA) {
        bool isBcast = (frame.dst == IRETH_ADDR_BROADCAST);

        // ACK automático para DATA frames dirigidos a este nodo (no broadcast)
        if (!isBcast) {
            sendAck(frame.src, frame.seq);
        }

        // Deduplicación: retransmisiones unicast (ACK perdido) y copias de broadcast.
        // Cada tipo lleva su propia secuencia en el emisor, así que se registran por separado.
        FrameDeduplicator& dedup = isBcast ? _bcastDeduplicator : _deduplicator;
        if (dedup.isDuplicate(frame.src, frame.seq)) {
            if (isBcast) {
                Serial.print(F("[IRETH] Copia de broadcast repetida descartada (src=0x"));
            } else {
                Serial.print(F("[IRETH] ⚠️ Trama duplicada descartada (src=0x"));
            }
            Serial.print(frame.src, HEX);
            Serial.print(F(" seq="));
            Serial.print(frame.seq);
            Serial.println(isBcast ? F(")") : F(") - ACK reenviado"));
            stats.rxDup++;
=======
    // ACK automático para DATA frames dirigidos a este nodo (no broadcast)
    if (frame.type == IRETH_TYPE_DATA && frame.dst != IRETH_ADDR_BROADCAST) {
        sendAck(frame.src, frame.seq);

        // Deduplicación Stop-and-Wait ARQ
        if (_deduplicator.isDuplicate(frame.src, frame.seq)) {
            Serial.print(F("[IRETH] ⚠️ Trama duplicada descartada (src=0x"));
            Serial.print(frame.src, HEX);
            Serial.print(F(" seq="));
            Serial.print(frame.seq);
            Serial.println(F(") - ACK reenviado"));
>>>>>>> catedra/main
            return false; // Descartar de la capa de aplicación
        }

        // Trama nueva: registrar secuencia
<<<<<<< HEAD
        dedup.updateSequence(frame.src, frame.seq);
        stats.rxData++;
=======
        _deduplicator.updateSequence(frame.src, frame.seq);
>>>>>>> catedra/main
    }

    return true;
}

// ============================================================
<<<<<<< HEAD
// Tramas recibidas durante send()
// ============================================================

void IREthernetClass::handleFrameDuringSend(IRFrame& frame) {
    // Si la cola está llena no se acepta (ni se envía ACK): el emisor reintentará
    if (_rxCount >= IRETH_RX_QUEUE_LEN) {
        Serial.println(F("[IRETH] Cola RX llena, trama ignorada (sin ACK)"));
        return;
    }
    if (!acceptFrame(frame)) {
        return;
    }
    _rxQueue[(_rxHead + _rxCount) % IRETH_RX_QUEUE_LEN] = frame;
    _rxCount++;
    Serial.print(F("[IRETH] Trama recibida durante TX encolada ("));
    Serial.print(_rxCount);
    Serial.println(F(" en cola)"));
}

bool IREthernetClass::dequeueFrame(IRFrame& frame) {
    if (_rxCount == 0) {
        return false;
    }
    frame = _rxQueue[_rxHead];
    _rxHead = (_rxHead + 1) % IRETH_RX_QUEUE_LEN;
    _rxCount--;
    return true;
}

// ============================================================
=======
>>>>>>> catedra/main
// Envío de ACK
// ============================================================

void IREthernetClass::sendAck(uint8_t dst, uint8_t seq) {
    delay(IRETH_SIFS_MS); // esperar SIFS antes de responder

    IRFrame ack;
    buildFrame(ack, dst, IRETH_TYPE_ACK, seq, nullptr, 0);

    Serial.print(F("[IRETH] Enviando ACK seq="));
    Serial.print(seq);
    Serial.print(F(" a dst=0x"));
    Serial.println(dst, HEX);

    sendFrame(ack);
}

// ============================================================
// Espera de ACK
// ============================================================

<<<<<<< HEAD
bool IREthernetClass::waitForAck(uint8_t from, uint8_t seq, uint16_t timeoutMs) {
    unsigned long start = millis();

    while (true) {
        unsigned long elapsed = millis() - start;
        if (elapsed >= timeoutMs) {
            break;
        }

        // Esperar un preamble IREthernet
        uint8_t addr, cmd;
        if (!recvNECPacket(addr, cmd, (uint16_t)(timeoutMs - elapsed))) {
            break;
        }
        if (addr != IRETH_PREAMBLE_ADDR || cmd != IRETH_PREAMBLE_CMD) {
            IRETH_NOTIFY_STRAY(NEC, addr, cmd);
=======
bool IREthernetClass::waitForAck(uint8_t seq, uint16_t timeoutMs) {
    unsigned long start = millis();

    while (millis() - start < timeoutMs) {
        // Esperar un preamble IREthernet
        uint8_t addr, cmd;
        if (!recvNECPacket(addr, cmd, timeoutMs - (uint16_t)(millis() - start))) {
            break;
        }
        if (addr != IRETH_PREAMBLE_ADDR || cmd != IRETH_PREAMBLE_CMD) {
>>>>>>> catedra/main
            continue; // no es un preamble IREthernet
        }

        Serial.println(F("[DEBUG TX] Preamble detectado mientras esperaba ACK"));

        // Recibir el cuerpo del frame
        IRFrame response;
<<<<<<< HEAD
        if (!receiveFrameBody(response, IRETH_PKT_TIMEOUT_MS)) {
=======
        if (!receiveFrameBody(response, 1000)) {
>>>>>>> catedra/main
            Serial.println(F("[DEBUG TX] Fallo recibir cuerpo de respuesta ACK"));
            continue;
        }

<<<<<<< HEAD
        // Verificar que es el ACK que esperamos. El origen también se valida porque
        // la secuencia es por destino: otro nodo podría confirmar un SEQ igual.
        if (response.type == IRETH_TYPE_ACK &&
            response.dst  == myAddress &&
            response.src  == from &&
            response.seq  == (seq & 0x0F)) {
            return true;
        } else if (response.type == IRETH_TYPE_DATA) {
            // Otro nodo transmitió datos mientras esperábamos: no descartarlos
            handleFrameDuringSend(response);
=======
        // Verificar que es el ACK que esperamos
        if (response.type == IRETH_TYPE_ACK &&
            response.dst  == myAddress &&
            response.seq  == (seq & 0x0F)) {
            return true;
>>>>>>> catedra/main
        } else {
            Serial.print(F("[DEBUG TX] Frame recibido no coincide: type="));
            Serial.print(response.type);
            Serial.print(F(" dst=0x"));
            Serial.print(response.dst, HEX);
<<<<<<< HEAD
            Serial.print(F(" src=0x"));
            Serial.print(response.src, HEX);
=======
>>>>>>> catedra/main
            Serial.print(F(" seq="));
            Serial.println(response.seq);
        }
    }
    return false;
}

// ============================================================
<<<<<<< HEAD
// Carrier sense + backoff
// ============================================================

void IREthernetClass::listenFor(uint16_t ms) {
    // Como delay(), pero atendiendo el canal: las tramas que lleguen se reciben y encolan
    unsigned long start = millis();
    while (millis() - start < ms) {
        isMediumBusy((uint16_t)(ms - (millis() - start)));
    }
}

void IREthernetClass::deferBackoff() {
    // Backoff aleatorio tras diferir (NAV o canal ocupado): si varios nodos esperaban
    // el mismo fin de transmisión, así no arrancan todos juntos al terminar el DIFS
    uint16_t backoff = (uint16_t)random(0, _cw) * IRETH_SLOT_MS;
    Serial.print(F("[IRETH] Backoff "));
    Serial.print(backoff);
    Serial.print(F(" ms (CW="));
    Serial.print(_cw);
    Serial.println(F(")"));
    listenFor(backoff);
}

bool IREthernetClass::channelClear() {
    // Esperar a que el canal quede libre. Diferir no cuenta como intento de transmisión
    // (los reintentos de send() son solo para tramas sin ACK); se acota con MAX_DEFER.
    for (uint8_t defer = 0; defer < IRETH_MAX_DEFER; defer++) {

        // --- Carrier sense virtual: respetar el NAV ---
        if (_navActive) {
            long remaining = (long)(_navUntil - millis());
            if (remaining > 0) {
                Serial.print(F("[IRETH] NAV activo, esperando "));
                Serial.print(remaining);
                Serial.println(F(" ms"));
                stats.deferrals++;
                listenFor((uint16_t)remaining);  // puede renovar el NAV si se oye otro DATA
                deferBackoff();
                continue;  // volver a verificar NAV y escuchar DIFS
            }
            _navActive = false;
        }

        // --- Carrier sense físico: escuchar DIFS ms ---
        if (!isMediumBusy(IRETH_DIFS_MS)) {
            return true;
        }

        Serial.println(F("[IRETH] Canal ocupado"));
        stats.deferrals++;
        deferBackoff();
    }

    Serial.println(F("[IRETH] ERROR: canal ocupado demasiado tiempo"));
    return false;
}

// ============================================================
// Broadcast — sin ACK, con repetición
// ============================================================

bool IREthernetClass::sendBroadcast(const IRFrame& frame) {
    uint8_t copies = 0;

    // Sin ACK no hay retransmisión: se envían varias copias con el mismo SEQ
    // y cada receptor se queda con la primera que le llegue
    while (copies < IRETH_BCAST_REPEAT) {
        if (!channelClear()) {
            break;
        }

        Serial.print(F("[IRETH] TX: dst=0xF seq="));
        Serial.print(frame.seq);
        Serial.print(F(" len="));
        Serial.print(frame.len);
        Serial.print(F(" copia="));
        Serial.print(copies + 1);
        Serial.print('/');
        Serial.println(IRETH_BCAST_REPEAT);

        // Cada copia lleva su índice en FLAGS: el receptor que se perdió las primeras
        // puede calcular cuándo terminó la primera (referencia común de tiempo)
        IRFrame copy = frame;
        copy.flags    = (frame.flags & ~IRETH_FLAG_COPY_MASK) | (copies << IRETH_FLAG_COPY_SHIFT);
        copy.checksum = computeChecksum(copy);
        sendFrame(copy);
        if (copies == 0) lastBcastRefMs = _lastTxEndMs;
        stats.txFrames++;
        copies++;
        _cw = IRETH_CW_MIN;
    }

    if (copies == 0) {
        Serial.println(F("[IRETH] ERROR: canal ocupado, broadcast no enviado"));
        stats.txFail++;
        return false;
    }
    Serial.print(F("[IRETH] Broadcast enviado ("));
    Serial.print(copies);
    Serial.print('/');
    Serial.print(IRETH_BCAST_REPEAT);
    Serial.println(F(" copias)"));
    stats.txOk++;
    if (!(frame.flags & IRETH_FLAG_MORE)) yieldChannel();
    return true;
}

// ============================================================
// send() — CSMA/CA con backoff exponencial
// ============================================================

void IREthernetClass::yieldChannel() {
    // Mensaje terminado: ceder el canal un rato antes de la próxima trama propia
    _navUntil  = millis() + IRETH_YIELD_MS;
    _navActive = true;
}

bool IREthernetClass::send(uint8_t dst, uint8_t* data, uint8_t len, bool moreFrags) {
    dst &= 0x0F;
    _cw = IRETH_CW_MIN;

    // El SEQ se consume siempre, haya éxito o no: si la trama llegó pero se perdieron
    // todos los ACK, repetirlo haría que el receptor descarte la próxima trama como duplicada
    uint8_t seq = _seqTo[dst] & 0x0F;
    _seqTo[dst]++;

    IRFrame frame;
    buildFrame(frame, dst, IRETH_TYPE_DATA, seq, data, len);
    if (moreFrags) {
        frame.flags |= IRETH_FLAG_MORE;
        frame.checksum = computeChecksum(frame);
    }

    // --- Broadcast: no necesita ACK ---
    if (dst == IRETH_ADDR_BROADCAST) {
        return sendBroadcast(frame);
    }

    for (uint8_t retry = 0; retry < IRETH_MAX_RETRY; retry++) {

        if (!channelClear()) {
            stats.txFail++;
            return false;
        }

        // --- Canal libre: enviar trama ---
        Serial.print(F("[IRETH] TX: dst=0x"));
        Serial.print(dst, HEX);
        Serial.print(F(" seq="));
        Serial.print(seq);
=======
// send() — CSMA/CA con backoff exponencial
// ============================================================

bool IREthernetClass::send(uint8_t dst, uint8_t* data, uint8_t len) {
    _cw = IRETH_CW_MIN;

    for (uint8_t retry = 0; retry < IRETH_MAX_RETRY; retry++) {

        // --- Carrier Sense: escuchar DIFS ms ---
        if (isMediumBusy(IRETH_DIFS_MS)) {
            // Canal ocupado → backoff aleatorio
            uint16_t slots   = (uint16_t)random(0, _cw);
            uint16_t backoff = slots * IRETH_SLOT_MS;

            Serial.print(F("[IRETH] Canal ocupado. Backoff "));
            Serial.print(backoff);
            Serial.print(F(" ms (CW="));
            Serial.print(_cw);
            Serial.println(F(")"));

            delay(backoff);

            // Doblar CW (Binary Exponential Backoff)
            if (_cw < IRETH_CW_MAX) _cw *= 2;
            continue; // volver a escuchar
        }

        // --- Canal libre: construir y enviar trama ---
        IRFrame frame;
        buildFrame(frame, dst, IRETH_TYPE_DATA, _seq & 0x0F, data, len);

        Serial.print(F("[IRETH] TX: dst=0x"));
        Serial.print(dst, HEX);
        Serial.print(F(" seq="));
        Serial.print(_seq & 0x0F);
>>>>>>> catedra/main
        Serial.print(F(" len="));
        Serial.print(len);
        Serial.print(F(" intento="));
        Serial.println(retry + 1);

        sendFrame(frame);
<<<<<<< HEAD
        stats.txFrames++;
        if (retry > 0) stats.txRetries++;

        // --- Esperar ACK ---
        if (waitForAck(dst, seq, IRETH_ACK_TIMEOUT_MS)) {
            Serial.println(F("[IRETH] ACK recibido. TX exitoso"));
            stats.txOk++;
            if (!moreFrags) yieldChannel();
=======

        // --- Broadcast: no necesita ACK ---
        if (dst == IRETH_ADDR_BROADCAST) {
            _seq++;
            _cw = IRETH_CW_MIN;
            Serial.println(F("[IRETH] Broadcast enviado OK"));
            return true;
        }

        // --- Esperar ACK ---
        if (waitForAck(_seq & 0x0F, IRETH_ACK_TIMEOUT_MS)) {
            Serial.println(F("[IRETH] ACK recibido. TX exitoso"));
            _seq++;
>>>>>>> catedra/main
            _cw = IRETH_CW_MIN;
            return true;
        }

        // --- Sin ACK: posible colisión o frame perdido ---
        Serial.print(F("[IRETH] Sin ACK (timeout). Reintento "));
        Serial.println(retry + 1);
        if (_cw < IRETH_CW_MAX) _cw *= 2;
<<<<<<< HEAD

        // Backoff aleatorio antes de reintentar: sin él, dos nodos que colisionaron
        // reintentan con el mismo período (trama + ACK timeout) y vuelven a chocar siempre
        uint16_t backoff = (uint16_t)random(0, _cw) * IRETH_SLOT_MS;
        Serial.print(F("[IRETH] Backoff tras fallo "));
        Serial.print(backoff);
        Serial.print(F(" ms (CW="));
        Serial.print(_cw);
        Serial.println(F(")"));
        listenFor(backoff);
    }

    Serial.println(F("[IRETH] ERROR: Max reintentos alcanzados. TX fallido"));
    stats.txFail++;
    return false;
}

// ============================================================
// Observación del canal (ESP32)
// ============================================================

#ifdef IRETH_OBSERVER
void IREthernetClass::notify(uint8_t kind, uint8_t info, uint8_t pkts, unsigned long startMs,
                             const IRFrame* frame) {
    if (_observer == nullptr) return;
    IRObsEvent ev;
    ev.kind    = kind;
    ev.info    = info;
    ev.pkts    = pkts;
    ev.startMs = startMs;
    ev.endMs   = (kind == IRETH_OBS_TX) ? _lastTxEndMs : millis();
    if (frame) ev.frame = *frame;
    else       memset(&ev.frame, 0, sizeof(ev.frame));
    _observer(ev);
}

void IREthernetClass::notifyStray(uint8_t proto, uint8_t addr, uint8_t cmd) {
    if (_observer == nullptr) return;
    IRFrame f;
    memset(&f, 0, sizeof(f));
    f.len        = 2;
    f.payload[0] = addr;
    f.payload[1] = cmd;
    notify(IRETH_OBS_STRAY, proto, 0, millis() - IRETH_NEC_PKT_MS, &f);
}
#endif

// ============================================================
// Estadísticas
// ============================================================

void IREthernetClass::printStats() {
    // Una sola línea con formato clave=valor para poder procesarla desde la PC
    Serial.print(F("[STATS] addr=0x"));  Serial.print(myAddress, HEX);
    Serial.print(F(" txFrames="));  Serial.print(stats.txFrames);
    Serial.print(F(" txRetries=")); Serial.print(stats.txRetries);
    Serial.print(F(" txOk="));      Serial.print(stats.txOk);
    Serial.print(F(" txFail="));    Serial.print(stats.txFail);
    Serial.print(F(" deferrals=")); Serial.print(stats.deferrals);
    Serial.print(F(" rxData="));    Serial.print(stats.rxData);
    Serial.print(F(" rxDup="));     Serial.print(stats.rxDup);
    Serial.print(F(" rxErrors="));  Serial.print(stats.rxErrors);
    Serial.print(F(" rxOthers="));  Serial.println(stats.rxOthers);
}
=======
    }

    Serial.println(F("[IRETH] ERROR: Max reintentos alcanzados. TX fallido"));
    return false;
}
>>>>>>> catedra/main
