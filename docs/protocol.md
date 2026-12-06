# Protocolo IREthernet — Especificación

## Resumen

**IREthernet** es un protocolo de capa de enlace de datos diseñado para comunicación  
multi-nodo sobre canal infrarrojo. Usa el protocolo NEC como capa física (modulación  
de portadora a 38 kHz) y define una trama propia transportada como secuencia de  
múltiples paquetes NEC consecutivos.

El protocolo implementa **CSMA/CA** (Carrier Sense Multiple Access with Collision Avoidance),  
el mismo mecanismo que usa IEEE 802.11 (WiFi), adaptado a las características del canal IR.

---

## Capa física: NEC sobre IR

### Paquete NEC estándar

Cada paquete NEC transmite 32 bits en ~67 ms:

```
Bit layout NEC:
┌────────────────┬────────────────┬─────────────┬─────────────────┐
│ Address (8b)   │ ~Address (8b)  │ Command (8b)│ ~Command (8b)   │
└────────────────┴────────────────┴─────────────┴─────────────────┘
                                                    67 ms total
```

IREthernet usa los campos **Address** y **Command** para transportar 2 bytes útiles por paquete.  
Los campos complementados (`~Address`, `~Command`) son manejados automáticamente por la  
librería `IRremote`.

### Timing

| Evento | Duración |
|--------|----------|
| Un paquete NEC completo | ~67 ms |
<<<<<<< HEAD
| Gap entre paquetes NEC dentro de una trama (`INTER_PKT`) | 100 ms |
| Separación entre inicios de paquetes consecutivos | ~170 ms |
| Trama DATA con 8 bytes de payload (8 paquetes) | ~1,4 s (medido) |
| Trama ACK (4 paquetes, 0 bytes de payload) | ~0,7 s |
=======
| Gap entre paquetes NEC dentro de una trama | 100 ms |
| Trama de 5 paquetes (4 bytes payload) | ~835 ms |
| Trama ACK (3 paquetes, 0 bytes payload) | ~501 ms |
>>>>>>> catedra/main

---

## Formato de trama IREthernet

Una trama se compone de N paquetes NEC consecutivos. Cada paquete transporta 2 bytes:  
`addr` (byte alto) y `cmd` (byte bajo).

```
Paquete 0: PREAMBLE
  addr = 0xAA
  cmd  = 0x55
  → Marca inicio de trama IREthernet

Paquete 1: ADDR/TYPE
  addr = (DST[3:0] << 4) | SRC[3:0]
  cmd  = (TYPE[3:0] << 4) | SEQ[3:0]
  → Direcciones origen/destino + tipo de frame + número de secuencia

Paquete 2: LEN/FLAGS
  addr = LEN       (longitud del payload, 0–8 bytes)
<<<<<<< HEAD
  cmd  = FLAGS     (bits de control, ver "Flags")
=======
  cmd  = FLAGS     (bits de control, reservado para futuro uso)
>>>>>>> catedra/main

Paquetes 3..N: PAYLOAD (2 bytes por paquete)
  addr = payload[2*i]
  cmd  = payload[2*i + 1]   (o 0x00 si el payload tiene longitud impar)

Paquete N+1: CHECKSUM
  addr = XOR checksum de todos los bytes de la trama
  cmd  = 0xEE   (marcador de fin de trama)
```

### Ejemplo: DATA frame de Nodo 0x1 a Nodo 0x3, payload = [0x80, 0x01]

```
Pkt 0: addr=0xAA, cmd=0x55   ← PREAMBLE
Pkt 1: addr=0x31, cmd=0x02   ← DST=0x3, SRC=0x1, TYPE=DATA(0x0), SEQ=2
Pkt 2: addr=0x02, cmd=0x00   ← LEN=2, FLAGS=0
Pkt 3: addr=0x80, cmd=0x01   ← payload[0]=0x80, payload[1]=0x01
Pkt 4: addr=0xAA^0x31^0x02^0x02^0x00^0x80^0x01 = XOR, cmd=0xEE  ← CHECKSUM/END
```

---

## Campos de la trama

### Direcciones (4 bits)

| Valor | Nodo |
|-------|------|
<<<<<<< HEAD
| `0x1` | Nodo A (Arduino Uno) |
| `0x2` | Nodo B (Arduino Uno) |
=======
| `0x1` | Nodo A (Arduino Uno/Nano) |
| `0x2` | Nodo B (Arduino Uno/Nano) |
>>>>>>> catedra/main
| `0x3` | Nodo C (ESP32 Wemos D1 R32) |
| `0xF` | Broadcast (todos los nodos) |
| `0x0` | Reservado |
| `0x4`–`0xE` | Disponibles para expansión |

### Tipos de frame (4 bits)

| Valor | Tipo | Descripción |
|-------|------|-------------|
| `0x0` | `DATA` | Trama de datos, espera ACK |
| `0x1` | `ACK` | Confirmación de recepción |
| `0x2` | `NAK` | Error en recepción (checksum inválido) |
| `0x3` | `BEACON` | Anuncio de presencia (futuro) |

<<<<<<< HEAD
### Flags (8 bits)

| Bit | Nombre | Significado |
|-----|--------|-------------|
| 0 | `MORE` (`IRETH_FLAG_MORE`) | More Fragments: el emisor sigue con otra trama del mismo mensaje. Los demás nodos extienden su NAV (ver CSMA/CA). |
| 1–2 | `COPY` (`IRETH_FLAG_COPY_MASK`) | Solo en broadcast: índice de la copia (0, 1 o 2). Ver "Referencia de tiempo del broadcast". En unicast va en 0. |
| 3–7 | — | Reservados (en 0) |

### Número de secuencia (4 bits)

Rango 0–15. El emisor lleva **un contador por destino** (y uno aparte para broadcast)
con valor inicial aleatorio, y **lo avanza en cada `send()`, haya éxito o no**. Si
repitiera el SEQ después de un fallo (por ejemplo, porque llegó la trama pero se
perdieron todos los ACK), el receptor descartaría la próxima trama como duplicada.

El receptor guarda el último SEQ aceptado de cada origen, por separado para unicast y
para broadcast. Una trama con el mismo SEQ es una retransmisión (o una copia de
broadcast): recibe ACK si es unicast, pero no se entrega a la aplicación.

### Capa de aplicación: fragmentación de strings

Los sketches transportan strings de hasta 96 bytes partidos en fragmentos:

```
payload[0]   = 0x40 (CONT) | 0x41 (END)
payload[1]   = (MSG_ID[3:0] << 4) | FRAG_IDX[3:0]
payload[2..] = hasta 6 bytes de texto
```

El receptor reensambla en un buffer por nodo origen y descarta el mensaje si llega un
fragmento fuera de secuencia, si empieza otro mensaje o si pasan 30 s sin fragmentos.
=======
### Número de secuencia (4 bits)

Rango 0–15, cicla automáticamente. En Stop-and-Wait (PoC actual) solo se usa para  
que el ACK referencie el frame correcto. El receptor descarta frames con el mismo  
SEQ que el último recibido (deduplicación básica).
>>>>>>> catedra/main

### Checksum

XOR de todos los bytes de la trama excepto el propio checksum:

```
checksum = dst ^ src ^ type ^ seq ^ len ^ flags ^ payload[0] ^ ... ^ payload[n-1]
```

---

## Protocolo de acceso al medio: CSMA/CA

### Parámetros

| Parámetro | Valor | Descripción |
|-----------|-------|-------------|
<<<<<<< HEAD
| `SIFS` | 120 ms | Short Inter-Frame Space: espera entre recibir una trama y enviar su ACK |
| `DIFS` | 200 ms | Distributed IFS: período de escucha antes de transmitir |
| `SLOT_TIME` | 200 ms | Unidad de backoff. Debe superar el tiempo de detección de una transmisión ajena (~170 ms). |
| `CW_MIN` | 2 | Contention Window inicial (slots) |
| `CW_MAX` | 16 | Contention Window máxima (slots) |
| `MAX_RETRY` | 5 | Transmisiones sin ACK antes de declarar fallo |
| `MAX_DEFER` | 10 | Esperas por canal ocupado/NAV antes de abandonar (no cuentan como reintentos) |
| `ACK_TIMEOUT` | 2000 ms | Tiempo máximo de espera del ACK |
| `INTER_PKT` | 100 ms | Gap entre paquetes NEC dentro de una trama |
| `PKT_TIMEOUT` | 400 ms | Espera máxima de cada paquete dentro de una trama ya iniciada |
| `NAV` | 1000 ms | Abstención al escuchar un DATA unicast ajeno (cubre su ACK) |
| `NAV_MORE` | 1400 ms | Ídem, si la trama trae `FLAG_MORE` (cubre también el inicio del fragmento siguiente) |
| `YIELD` | 1000 ms | Espera del emisor al terminar un mensaje, para ceder el canal |
| `BCAST_REPEAT` | 3 | Copias de cada trama broadcast |
| `RX_QUEUE_LEN` | 3 | Tramas recibidas durante una transmisión propia que se guardan |
=======
| `SIFS` | 120 ms | Short Inter-Frame Space: tiempo mínimo entre trama y su ACK |
| `DIFS` | 200 ms | Distributed IFS: período de escucha antes de transmitir |
| `SLOT_TIME` | 100 ms | Unidad mínima de backoff |
| `CW_MIN` | 2 | Contention Window inicial (slots) |
| `CW_MAX` | 16 | Contention Window máxima (slots) |
| `MAX_RETRY` | 5 | Reintentos antes de declarar fallo |
| `ACK_TIMEOUT` | 2000 ms | Tiempo máximo de espera del ACK |
| `INTER_PKT` | 100 ms | Gap entre paquetes NEC dentro de una trama |
>>>>>>> catedra/main

### Máquina de estados del transmisor

```
<<<<<<< HEAD
send(dst, data, moreFrags)
  │  SEQ = seqTo[dst]++          (se consume siempre)
  ▼
┌──────────────────────────────────────────────────────────────┐
│ ESPERAR CANAL (hasta MAX_DEFER veces; no consume reintentos)  │
│   NAV activo?  → escuchar hasta que venza → backoff → repetir │
│   escuchar DIFS: ¿silencio?                                   │
│     no → backoff [0, CW) × SLOT → repetir                     │
│     sí → TRANSMITIR                                           │
└───────────────────────────────┬──────────────────────────────┘
                                ▼
                     TRANSMITIR trama (FLAG_MORE si moreFrags)
                                │
            broadcast ──────────┼──────────── unicast
                │                               │
     repetir hasta 3 copias              ESPERAR ACK (ACK_TIMEOUT)
                │                    (las DATA ajenas se encolan)
                ▼                         │ ok             │ timeout
              ÉXITO ◄─────────────────────┘                ▼
                │                                  CW = min(2·CW, CW_MAX)
     si !moreFrags: NAV propio = YIELD             backoff [0, CW) × SLOT
                                                   ¿retry < MAX_RETRY?
                                                     sí → ESPERAR CANAL
                                                     no → ERROR
```

Todas las esperas (backoff, NAV, yield) se hacen **escuchando el canal**: las tramas
que llegan mientras tanto se reciben, se confirman con ACK si corresponde y se
encolan para la aplicación.

### Carrier sense virtual (NAV)

Cuando un nodo escucha un DATA unicast dirigido a otro, sabe que el destino va a
responder con un ACK unos 220 ms después. Si solo esperara DIFS, podría transmitir
encima de ese ACK. Por eso considera el canal ocupado durante `NAV` ms (1000), o
`NAV_MORE` ms (1400) si la trama trae `FLAG_MORE`. El NAV extendido alcanza para que el
siguiente fragmento del emisor empiece a escucharse antes de que termine, así el
mensaje fragmentado se completa sin interrupciones.

Al terminar un mensaje, el emisor activa su propio NAV durante `YIELD` ms. Sin esto, un
nodo con tráfico continuo deja sin canal a los demás (inanición, medida en las pruebas
del 2026-10-25).

=======
                      ┌─────────────────────────┐
                      │         IDLE             │
                      │  (nodo no transmite)      │
                      └──────────┬──────────────-┘
                                 │ quiero transmitir
                                 ▼
                      ┌─────────────────────────┐
                      │   CARRIER SENSE          │
                      │  Escuchar por DIFS       │
                      │  (200 ms)                │
                      └──────────┬───────────────┘
                    libre        │        ocupado
               ┌─────────────────┘         │
               ▼                           ▼
  ┌────────────────────┐      ┌────────────────────────┐
  │   TRANSMIT         │      │   BACKOFF               │
  │   Enviar trama     │      │   Esperar random        │
  └─────────┬──────────┘      │   [0..CW] * SLOT_TIME  │
            │                 │   CW se duplica         │
            │                 └────────────┬───────────-┘
            ▼                              │ backoff expiró
  ┌────────────────────┐                   │
  │   WAIT ACK         │◄──────────────────┘
  │   (ACK_TIMEOUT)    │     (re-intentar carrier sense)
  └─────────┬──────────┘
     OK      │       NO ACK
  ┌──────────┘         │
  ▼                    ▼
ÉXITO             retry++ / CW*=2
                  retry >= MAX_RETRY?
                       │ sí
                       ▼
                    ERROR
```

>>>>>>> catedra/main
### Detección de colisión (implícita por ausencia de ACK)

El canal IR no permite detección de colisión durante la transmisión (no se puede  
escuchar el propio canal mientras se emite). La colisión se infiere cuando el  
transmisor **no recibe ACK** dentro del timeout. El backoff exponencial reduce la  
probabilidad de colisiones repetidas.

<<<<<<< HEAD
### ¿Qué pasa si dos nodos quieren transmitir a la vez?

Es la situación que cubre el CSMA/CA; no hace falta un mecanismo aparte (un "watchdog"
del canal). Hay tres defensas, en orden:

1. **Evitarla.** Antes de transmitir, cada nodo escucha el canal durante DIFS (200 ms)
   y respeta el NAV. Si el canal está ocupado, espera a que se libere y suma un backoff
   **aleatorio**, distinto en cada nodo. Dos nodos que esperaban el mismo fin de
   transmisión no arrancan juntos.
2. **Detectarla.** Si igual coinciden (los dos terminaron su espera en el mismo slot de
   200 ms), las tramas se pisan, el receptor no puede decodificarlas y no manda ACK.
   Cada emisor detecta la colisión porque **vence su timeout de ACK** (2 s): ningún
   nodo se queda esperando para siempre.
3. **Resolverla.** Cada emisor reintenta tras un backoff aleatorio de [0, CW) slots,
   con CW que se duplica en cada fallo (2, 4, 8, 16 slots). La probabilidad de volver
   a coincidir baja con cada intento. Después de `MAX_RETRY` (5) intentos, `send()`
   devuelve error a la aplicación; si el canal estuvo ocupado demasiado tiempo
   (`MAX_DEFER` = 10 esperas), también abandona. En ningún caso un nodo queda trabado.

Validado en hardware el 2026-10-25 (bitácora 2.10 a 2.12): B y C mandándole 5 strings
cada uno a A al mismo tiempo, 10/10 entregados, con un reintento por nodo. El nodo C,
como observador del canal, muestra estas colisiones en vivo: tramas rotas (`[OBS] ERR`)
y retransmisiones (`nota=retx`), ver [interfaz_serie.md](interfaz_serie.md).

=======
>>>>>>> catedra/main
### Flujo de recepción y ACK

```
Receptor detecta PREAMBLE (0xAA/0x55)
    → bloquea para recibir el resto de la trama
    → verifica checksum
    → si OK y DST == myAddr o BROADCAST:
        si TYPE == DATA y DST != BROADCAST:
<<<<<<< HEAD
            esperar SIFS (120 ms)
            enviar ACK frame
        entregar payload a la aplicación
        si es duplicada (mismo SEQ que la última de ese origen): ACK sí, entrega no
    → si DST es otro nodo y TYPE == DATA:
        activar NAV (1000 ms, o 1400 ms si trae FLAG_MORE)
    → si falta un paquete por más de PKT_TIMEOUT, o checksum/END inválidos:
        descartar (sin NAK: el transmisor reintenta por timeout)
=======
            esperar SIFS (50 ms)
            enviar ACK frame
        entregar payload a la aplicación
    → si checksum inválido:
        enviar NAK (opcional, el transmisor reintenta por timeout de todas formas)
>>>>>>> catedra/main
```

---

## Consideraciones de implementación

### Por qué Stop-and-Wait para el PoC

En la implementación actual se usa **Stop-and-Wait**: el transmisor envía un frame  
y espera el ACK antes de enviar el siguiente. Esto simplifica enormemente la lógica  
de la máquina de estados y es suficiente para demostrar CSMA/CA con 3 nodos.

Una implementación más avanzada podría usar **Sliding Window** (como en TCP) para  
mejorar el throughput, pero dado el bajo bitrate del canal IR no es prioritario.

### Conflicto Timer en Arduino

En Arduino Uno/Nano (ATmega328P), `IRremote` usa **Timer2** tanto para generar  
la portadora de 38 kHz (TX) como para temporizar la recepción (RX). Para evitar  
conflictos, antes de enviar se llama a `IrReceiver.stop()` y después del envío  
a `IrReceiver.restartAfterSend()`.

### Autorecepción

Un nodo puede "verse a sí mismo" si el receptor IR está encendido mientras transmite.  
El uso de `IrReceiver.stop()` antes de cada transmisión evita este problema.

### Broadcast y ACK

<<<<<<< HEAD
Los frames con DST=0xF (broadcast) **no generan ACK**. Si múltiples nodos
respondieran simultáneamente al mismo broadcast, las respuestas colisionarían.

Como no hay retransmisión, cada trama broadcast se emite `BCAST_REPEAT` = 3 veces con
el mismo SEQ, y cada receptor se queda con la primera copia que le llega. El costo es
el triple de tiempo de canal. En las pruebas, un receptor recibió 44 de 45 copias y
los 5 mensajes llegaron completos.

### Referencia de tiempo del broadcast

Cada copia lleva su índice en los bits 1–2 de FLAGS (0, 1, 2). Así, cualquier receptor
puede calcular el instante en que **terminó la primera copia**, aunque se la haya
perdido:

```
ref = instante de recepción − índice × BCAST_PERIOD(len)
BCAST_PERIOD(len) = duración de la trama + DIFS (+ BCAST_EXTRA, medido en hardware)
```

El emisor guarda el mismo instante (`lastBcastRefMs`) al terminar la primera copia, y
los receptores lo obtienen con `bcastRefMs(frame)`. Es la referencia común de tiempo
que usa el arranque coordinado `GO` de la aplicación (ver
[nodo_maestro.md](nodo_maestro.md)). La precisión esperada es de unos milisegundos (lo
que tarda IRremote en entregar el paquete). Supone el canal libre entre copias: si una
copia tuvo que esperar por canal ocupado, la referencia de los que recibieron una copia
posterior se corre.

**Limitación:** cada nodo mide el tiempo con su propio reloj. El del Arduino Uno es un
resonador cerámico (tolerancia de hasta ±0,5 %), así que dos nodos pueden separarse
hasta ~5 ms por segundo después del GO. Alcanza para arrancar juntos, pero en corridas
largas con ranuras de tiempo (ALOHA ranurado) conviene repetir el GO.

=======
Los frames con DST=0xF (broadcast) **no generan ACK**. Si múltiples nodos  
respondieran simultáneamente al mismo broadcast, las respuestas colisionarían.

>>>>>>> catedra/main
---

## Comparación con IEEE 802.3 (Ethernet)

| Característica | Ethernet 802.3 | IREthernet |
|----------------|----------------|------------|
| Acceso al medio | CSMA/CD | CSMA/CA |
| Detección colisión | Eléctrica (mid-TX) | Implícita (ACK timeout) |
| Capa física | Cable coaxial / par trenzado | IR 38 kHz (NEC) |
<<<<<<< HEAD
| Velocidad | 10 Mbps (original) | ~2 B/s (~16 bit/s) de goodput medido en unicast; ~1,4 s por trama de 8 bytes |
=======
| Velocidad | 10 Mbps (original) | ~2 bytes / 600 ms ≈ ~3 bps útiles |
>>>>>>> catedra/main
| Direcciones | 48 bits (MAC) | 4 bits (hasta 15 nodos) |
| Checksum | CRC-32 | XOR simple |
| Retransmisión | No (best-effort) | Sí (hasta MAX_RETRY=5) |
| Longitud máxima frame | 1500 bytes payload | 8 bytes payload |
