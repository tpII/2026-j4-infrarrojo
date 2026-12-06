# Bitácora de Desarrollo y Resolución de Problemas — IREthernet 2026

> Documento técnico de registro de desarrollo, problemas de hardware/software enfrentados, soluciones aplicadas y validación empírica del protocolo IREthernet.

---

## Índice
1. [Resumen del Proyecto y Objetivo](#1-resumen-del-proyecto-y-objetivo)
2. [Problemas Enfrentados y Soluciones Técnicas](#2-problemas-enfrentados-y-soluciones-técnicas)
   - [2.1 Linker: Colisión de Símbolos (`multiple definition of ...`)](#21-linker-colisión-de-símbolos-multiple-definition-of-)
   - [2.2 Capa Física: El Mito del Pin D11 y el Hardware Timer2](#22-capa-física-el-mito-del-pin-d11-y-el-hardware-timer2)
   - [2.3 Alimentación Simulada Directa (Sin Jumpers) y Polaridad](#23-alimentación-simulada-directa-sin-jumpers-y-polaridad)
   - [2.4 Clasificación de Protocolo en IRremote 4.x: NEC vs ONKYO](#24-clasificación-de-protocolo-en-irremote-4x-nec-vs-onkyo)
   - [2.5 Timings de Capa de Enlace: Inter-Packet Gap, SIFS y AGC Recovery](#25-timings-de-capa-de-enlace-inter-packet-gap-sifs-y-agc-recovery)
   - [2.6 Transición Half-Duplex TX ➔ RX y Limpieza de Buffers](#26-transición-half-duplex-tx--rx-y-limpieza-de-buffers)
   - [2.7 Fragmentación de Mensajes y el Problema del ACK Perdido (Deduplicación)](#27-fragmentación-de-mensajes-y-el-problema-del-ack-perdido-deduplicación)
   - [2.8 Mezcla de Mensajes en el Reensamblado (Fragmentos Huérfanos)](#28-mezcla-de-mensajes-en-el-reensamblado-fragmentos-huérfanos)
   - [2.9 Fallas de Recepción en Broadcast](#29-fallas-de-recepción-en-broadcast)
   - [2.10 Colisiones Sincronizadas: Faltaba el Backoff Tras un Fallo](#210-colisiones-sincronizadas-faltaba-el-backoff-tras-un-fallo)
   - [2.11 Timeout por Paquete y ACK sin Protección (NAV)](#211-timeout-por-paquete-y-ack-sin-protección-nav)
   - [2.12 Fragmentos Interrumpidos e Inanición (More Fragments y Cesión del Canal)](#212-fragmentos-interrumpidos-e-inanición-more-fragments-y-cesión-del-canal)
   - [2.13 Brownout de la ESP32 al Encender el WiFi](#213-brownout-de-la-esp32-al-encender-el-wifi)
   - [2.14 El Observador no Reconoce las Colisiones Sincronizadas](#214-el-observador-no-reconoce-las-colisiones-sincronizadas)
3. [Features y Comportamientos Validados en los Logs](#3-features-y-comportamientos-validados-en-los-logs)
4. [Análisis Forense de los Logs Reales Obtenidos](#4-análisis-forense-de-los-logs-reales-obtenidos)
5. [Validación en Hardware (2026-10-25)](#5-validación-en-hardware-2026-10-25)
6. [Validación en Hardware del Monitor del Canal y el GO (2026-12-04)](#6-validación-en-hardware-del-monitor-del-canal-y-el-go-2026-12-04)

---

## 1. Resumen del Proyecto y Objetivo

El objetivo principal es implementar un protocolo de capa de enlace y control de acceso al medio compartido (MAC) inspirado en Ethernet (**CSMA/CA** + **Stop-and-Wait ARQ**) sobre un canal infrarrojo inalámbrico broadcast, permitiendo que múltiples nodos idénticos (Arduino Uno/Nano y ESP32) se comuniquen de forma peer-to-peer sin requerir una topología maestro-esclavo.

---

## 2. Problemas Enfrentados y Soluciones Técnicas

### 2.1 Linker: Colisión de Símbolos (`multiple definition of ...`)

#### El Problema
Al compilar con `arduino-cli`, el compilador arrojó cientos de errores de linkeo (`ld returned 1 exit status` con `multiple definition of FeedbackLEDControl`, `IrReceiver`, `IrSender`, etc.).

#### Causa Raíz
A diferencia de librerías clásicas de C++, la versión 4.x de `IRremote` adoptó una arquitectura *"header-only / inline implementation"* en `IRremote.hpp`. Al incluir `#include <IRremote.hpp>` dentro del encabezado `IREthernet.h`, tanto `node_A.ino` como `IREthernet.cpp` compilaron una copia independiente de las funciones y variables globales de IRremote. En la fase de enlazado (`ld`), el linker encontró los mismos símbolos generados en dos objetos (`.o`) distintos.

#### Solución
- Se eliminó `#include <IRremote.hpp>` de `IREthernet.h`. El header de IREthernet solo expone la API pública con tipos estándar de C++ (`uint8_t`, `bool`, etc.).
- Se incluyó `IRremote.hpp` **únicamente** dentro de `IREthernet.cpp` (una sola unidad de traducción).

---

### 2.2 Capa Física: El Mito del Pin D11 y el Hardware Timer2

#### El Problema
El emisor IR no emitía fotones (verificado inicialmente con la cámara del teléfono y de la Mac: el LED no destellaba).

#### Causa Raíz
El microcontrolador **ATmega328P** (Arduino Uno/Nano) no genera la portadora de modulación de 38 kHz por software (bit-banging), ya que consumiría todo el procesamiento de la CPU. En su lugar, utiliza el temporizador periférico **Timer2** por hardware.  
En la arquitectura del ATmega328P, la salida comparadora `OC2B` del Timer2 está físicamente conectada por silicio al **Pin Digital 3 (PD3)**. Aunque por software se intentaba invocar `IrSender.begin(11)`, la biblioteca `IRremote` para AVR compila obligatoriamente el PWM por hardware ruteado al pin **D3**. En el pin 11 nunca se generaba la modulación de 38 kHz.

#### Solución
Se reasignó la señal del emisor al pin nativo **D3**.

---

### 2.3 Alimentación Simulada Directa (Sin Jumpers) y Polaridad

#### El Problema
El objetivo pedagógico era insertar los módulos directamente en los headers hembra del Arduino sin protoboard ni cables puente (jumpers). Inicialmente el receptor no encendía su LED testigo y el emisor no transmitía.

#### Causa Raíz
Los pines adyacentes a la señal fueron configurados como pines de alimentación simulada (`OUTPUT HIGH` para VCC y `OUTPUT LOW` para GND). Sin embargo, el orden físico de las patitas de los módulos del fabricante chino no coincidía con el código original:
- **Módulo Receptor:** Pines impresos `Y`, `R`, `G` (Yellow = Señal, Red = VCC, Ground = GND).  
  Al clavarlo en D2-D3-D4, la patita `R` (VCC) quedó en D3 y `G` (GND) en D4. El software configuraba D3 como LOW y D4 como HIGH (polaridad inversa).
- **Módulo Emisor:** Pines `S`, `[Medio]`, `-`.  
  Al clavarlo en D3-D4-D5, la patita `Medio` (VCC) quedó en D4 y `-` (GND) en D5.

#### Solución
Se remapearon los pines y la lógica de polarización en el `setup()`:
```cpp
// Emisor en pines D3, D4, D5:
pinMode(3, OUTPUT); // D3: Señal TX (S)
pinMode(4, OUTPUT); digitalWrite(4, HIGH); // D4: VCC (Medio)
pinMode(5, OUTPUT); digitalWrite(5, LOW);  // D5: GND (-)

// Receptor en pines D8, D9, D10:
pinMode(8, INPUT);  // D8: Señal RX (Y)
pinMode(9, OUTPUT); digitalWrite(9, HIGH); // D9: VCC (R)
pinMode(10, OUTPUT); digitalWrite(10, LOW); // D10: GND (G)
```

---

### 2.4 Clasificación de Protocolo en IRremote 4.x: NEC vs ONKYO

#### El Problema
El receptor detectaba la presencia óptica del paquete (`LED indicador del sensor encendía`), pero la capa IREthernet descartaba la trama con timeout: `[IRETH] Timeout esperando addr/type pkt`.

#### Causa Raíz
Al inspeccionar los paquetes con logs crudos de depuración, se observó:
```text
[DEBUG RX] proto=7 raw=0xAA5555AA addr=0xAA cmd=0x55  <-- Preamble (clasificado como NEC = 7)
[DEBUG RX] proto=8 raw=0xFF00DE21 addr=0x21 cmd=0x00  <-- Payload (clasificado como ONKYO = 8)
```
El protocolo NEC estándar utiliza una dirección de 8 bits y su complemento a 8 bits. Cuando transmitimos campos binarios arbitrarios como `(dst << 4) | src` donde la dirección no es estrictamente complementaria a la norma de electrónica de consumo tradicional, la biblioteca `IRremote` 4.x clasifica el paquete internamente bajo el enum `ONKYO` (protocolo 8) en lugar de `NEC` (protocolo 7).  
El código de recepción filtraba con `if (proto == NEC)`, descartando el segundo paquete.

#### Solución
Se amplió el criterio de aceptación del filtro de demodulación para permitir variantes compatibles de modulación por distancia de pulso (NEC y ONKYO):
```cpp
if (raw != 0 && (proto == NEC || proto == ONKYO)) { ... }
```

---

### 2.5 Timings de Capa de Enlace: Inter-Packet Gap, SIFS y AGC Recovery

#### El Problema
Al transmitir tramas compuestas por múltiples paquetes NEC consecutivos, el receptor decodificaba el preámbulo pero perdía los paquetes subsiguientes por timeout o error de checksum.

#### Causa Raíz
1. **Control Automático de Ganancia (AGC) del Receptor:**  
   Los receptores IR integrados (tipo VS1838B) tienen un circuito de ganancia automática interno. Ráfagas infrarrojas prolongadas sin tiempo de reposo saturan el transistor óptico. Un paquete NEC tarda aproximadamente 67 ms en emitirse. Con un gap de solo 50 ms entre paquetes, el AGC no se estabilizaba para el paquete siguiente.
2. **SIFS (Short Inter-Frame Space) insuficiente:**  
   El SIFS inicial era de 50 ms. El emisor todavía estaba apagando la portadora del último paquete cuando el receptor ya estaba disparando el ACK, generando colisión temporal con el propio canal.

#### Solución
- Se incrementó el **Inter-Packet Gap (`IRETH_INTER_PKT_MS`)** a **100 ms**.
- Se incrementó el **SIFS (`IRETH_SIFS_MS`)** a **120 ms**.
- Se ajustó el **ACK Timeout (`IRETH_ACK_TIMEOUT_MS`)** a **2000 ms** para dar margen completo al ciclo de ida y vuelta.

---

### 2.6 Transición Half-Duplex TX ➔ RX y Limpieza de Buffers

#### El Problema
El emisor transmitía correctamente y el receptor recibía y contestaba el ACK, pero el emisor nunca registraba la llegada del ACK (`Sin ACK (timeout)`). Además, en reintentos posteriores el receptor quedaba "sordo".

#### Causa Raíz
En el microcontrolador ATmega328P, el Timer2 conmuta entre generar PWM (en emisión) y muestrear pulsos (en recepción).  
Al finalizar la transmisión de un frame, la biblioteca ejecutaba `IrReceiver.restartAfterSend()`. Sin embargo, esto dejaba el buffer de decodificación sucio con el último pulso remanente emitido por el propio LED del nodo. Al no invocarse explícitamente `IrReceiver.resume()`, la interrupción de captura quedaba bloqueada esperando que la CPU leyera el resultado anterior, imposibilitando la captura del preámbulo entrante del ACK.

#### Solución
En `IREthernet.cpp`, dentro de `sendFrame()`, se agregó la secuencia explícita de estabilización y reinicio de buffer:
```cpp
delay(20);             // Disipación de remanente óptico
IrReceiver.start();    // Habilita interrupción de Timer
IrReceiver.resume();   // Limpia buffer de recepción y rearma máquina de estados
```

---

### 2.7 Fragmentación de Mensajes y el Problema del ACK Perdido (Deduplicación)

#### El Problema
Al implementar la fragmentación de strings largos (mensajes de más de 8 bytes partidos en múltiples tramas de 7 bytes) y mover físicamente la placa durante la transmisión, el mensaje reconstruido en el receptor contenía fragmentos repetidos.  
Por ejemplo, enviando `"Hola fondo norte"` (16 bytes), el receptor reconstruyó `"Hola fondo norndo norte"` (23 bytes), duplicando el fragmento `"ndo nor"`.

#### Causa Raíz (Anatomía del ACK Perdido en Stop-and-Wait ARQ)
1. El emisor transmitió el Fragmento 1 (`seq=4`, `"ndo nor"`).
2. El receptor lo recibió correctamente, lo agregó a su buffer de ensamblado y emitió el `ACK seq=4`.
3. Al mover la placa, el haz óptico del ACK se desalineó y nunca llegó al emisor.
4. El emisor, tras agotar el timeout de ACK, interpretó que el paquete no había llegado y retransmitió el Fragmento 1 (`seq=4`).
5. El receptor recibió el reintento. Como no contaba con un filtro de números de secuencia pasados, trató la retransmisión como si fuese un paquete nuevo, concatenando `"ndo nor"` por segunda vez en el buffer.

#### Solución: Módulo `FrameDeduplicator`
Se implementó un deduplicador formal por emisor (`src`) de 16 estados (`last_seq[16]`):
- Al recibir una trama DATA, el receptor **siempre reenvía el ACK** hacia el emisor para destrabarlo.
- Si `isDuplicate(src, seq)` es verdadero (la secuencia recibida es igual a la última procesada de ese nodo), la capa de enlace **descarta la trama (`return false`)** sin entregarla a la aplicación.
- Si la secuencia es nueva, se registra con `updateSequence(src, seq)` y se entrega a la capa superior.

### 2.8 Mezcla de Mensajes en el Reensamblado (Fragmentos Huérfanos)

#### El Problema
A veces, cuando un nodo transmitía dos mensajes seguidos, el receptor reconstruía un texto desordenado: parte del primer mensaje quedaba pegada a palabras del segundo. El emisor no mostraba ningún error en esa transmisión; el problema solo se veía en la recepción.

#### Causa Raíz
El reensamblado usaba un único buffer global, que solo se vaciaba al llegar un fragmento `END`. El encabezado de aplicación tenía un solo byte (`CONT`/`END`), sin índice de fragmento ni identificador de mensaje, así que el receptor no podía detectar un mensaje incompleto. Si el `END` no llegaba, el mensaje siguiente se concatenaba detrás de los fragmentos acumulados. Había tres escenarios que llevaban a esto:
1. **El emisor abortaba a mitad del mensaje** (5 reintentos sin ACK) y no avisaba.
2. **Falso duplicado por SEQ reutilizado:** `_seq` avanzaba solo si había éxito. Si la trama llegaba pero se perdían todos sus ACK, el mensaje siguiente salía con el mismo SEQ. El receptor lo tomaba como retransmisión, le mandaba ACK **y lo descartaba**, así que se perdía el primer fragmento del mensaje nuevo sin que nadie se enterara.
3. **Pérdida de un fragmento de broadcast**, que no tiene ACK ni retransmisión.

#### Solución
- **Encabezado de fragmento de 2 bytes:** `[CONT|END] [MSG_ID(4b) | FRAG_IDX(4b)]`, con hasta 6 bytes de texto por trama y mensajes de hasta 96 bytes.
- **Un buffer de reensamblado por nodo origen.** Un mensaje a medias se descarta, con aviso, en tres casos: llega un fragmento fuera de secuencia, empieza otro mensaje o pasan 30 s sin fragmentos.
- **SEQ por destino**, que avanza siempre, haya éxito o no, y arranca en un valor aleatorio. Así un reinicio del nodo tampoco provoca falsos duplicados.
- `waitForAck` también verifica el origen del ACK.

### 2.9 Fallas de Recepción en Broadcast

#### El Problema
Los broadcasts se perdían en recepción más seguido que los unicast, y el emisor siempre informaba `Broadcast enviado OK`.

#### Causa Raíz
1. **Sin ACK no hay retransmisión.** En unicast, los reintentos ocultan la tasa de error del canal; en broadcast, cualquier pérdida es definitiva.
2. **Receptores ocupados transmitiendo.** Si un nodo estaba dentro de su propio `send()`, la trama se perdía: en el carrier sense se consumía el preámbulo solo para concluir "canal ocupado", y mientras esperaba un ACK la trama se recibía completa pero se descartaba porque no era el ACK esperado.

#### Solución
- **Cada trama broadcast se emite 3 veces** (`IRETH_BCAST_REPEAT`) con el mismo SEQ. El receptor descarta las copias con un deduplicador propio del broadcast.
- **Cola de recepción de 3 tramas** para las tramas que llegan mientras el nodo transmite (durante el carrier sense, el backoff o la espera de ACK). Si la cola está llena, la trama no recibe ACK y el emisor la reintenta.

### 2.10 Colisiones Sincronizadas: Faltaba el Backoff Tras un Fallo

#### El Problema
Prueba con dos nodos (B y C) mandándole un string a A al mismo tiempo: chocaron **en los 5 intentos**, separados por menos de 70 ms, y los dos abortaron.

#### Causa Raíz
Después de un intento sin ACK, `send()` duplicaba la CW pero reintentaba **sin ningún backoff aleatorio**. Cada intento dura lo mismo (trama + 2 s de timeout de ACK), así que dos nodos que chocaban una vez quedaban sincronizados para siempre. Este defecto ya estaba en la versión original.

#### Solución
- **Backoff aleatorio de [0, CW) slots** después de cada intento fallido, sin dejar de escuchar el canal (`listenFor()`).
- **Slot de 100 a 200 ms.** Un nodo tarda unos 170 ms en detectar a otro que empezó a transmitir: 100 ms de pausa inicial en `sendFrame` más 67 ms del paquete NEC del preámbulo. Con slots de 100 ms, dos nodos en slots contiguos seguían chocando.

### 2.11 Timeout por Paquete y ACK sin Protección (NAV)

#### El Problema
Con el backoff corregido, la contención siguió perdiendo tramas que deberían haber llegado.

#### Causa Raíz
1. **Timeout por paquete de 1000 ms.** A perdió un paquete de una trama de B y siguió esperando. Mientras tanto C empezó a transmitir, A tomó el preámbulo de C como fin de la trama de B (`END marker invalido: 0x55`) y **se perdieron las dos tramas**.
2. **El ACK no estaba protegido.** Un tercer nodo que escuchaba un DATA ajeno solo esperaba DIFS más un backoff que podía ser 0, y transmitía encima del ACK del destino.
3. **Las esperas por canal ocupado gastaban intentos**, así que un nodo podía abortar sin haber llegado a transmitir 5 veces.

#### Solución
- **`IRETH_PKT_TIMEOUT_MS = 400`.** Los paquetes llegan cada ~170 ms, así que una trama rota se abandona enseguida.
- **NAV (carrier sense virtual, como en 802.11):** después de escuchar un DATA unicast dirigido a otro nodo, el canal se considera ocupado durante 1000 ms, lo que dura el ACK.
- **Después del NAV o de encontrar el canal ocupado, backoff aleatorio** antes del DIFS.
- **Las esperas no cuentan como intentos.** Tienen su propio límite (`IRETH_MAX_DEFER = 10`).

### 2.12 Fragmentos Interrumpidos e Inanición (More Fragments y Cesión del Canal)

#### El Problema
1. Cuando el que esperaba terminaba su NAV, el emisor ya salía con el fragmento siguiente del mismo mensaje. En el log, el DIFS del que esperaba terminó **10 ms antes** de poder detectar ese preámbulo, y chocaron.
2. Para solucionarlo se extendió el NAV, pero eso también protegía el **mensaje siguiente** de un emisor con tráfico continuo, y el otro nodo nunca conseguía el canal (inanición). Con 5 mensajes por nodo, B abortó uno por `canal ocupado demasiado tiempo`. A descartó correctamente los 12 bytes que había recibido de ese mensaje.

#### Solución (equivalente a 802.11)
- **Bit `IRETH_FLAG_MORE` en FLAGS** (antes reservado). La aplicación lo activa en todos los fragmentos salvo el último. Quien escucha un DATA con ese bit aplica un NAV de 1400 ms (`IRETH_NAV_MORE_MS`): alcanza para que el fragmento siguiente del emisor se escuche antes de que termine su DIFS, y así el mensaje se completa sin interrupciones. Sin el bit, el NAV es de 1000 ms.
- **Cesión del canal:** al terminar un mensaje (trama sin el bit), el emisor espera `IRETH_YIELD_MS = 1000` antes de su próxima trama. Así el nodo que estaba esperando toma el canal.

#### Resultado
B y C mandándole 5 strings cada uno a A al mismo tiempo: **10/10 mensajes entregados**, alternados B/C/B/C, con 1 solo reintento por nodo en 15 y 20 tramas.

### 2.13 Brownout de la ESP32 al Encender el WiFi

#### El Problema
Con el firmware del nodo maestro (paso 1: punto de acceso WiFi y registro en vivo), la ESP32 arrancaba, imprimía el banner y el menú, y medio segundo después se reiniciaba con `E BOD: Brownout detector was triggered`. Quedaba en un bucle de reinicios. Pasó igual en dos puertos USB distintos de la PC (2026-11-03).

#### Causa Raíz
Al encender la radio, la ESP32 calibra el PHY y tiene un pico de corriente de varios cientos de mA. Alimentada por USB con el cable micro-USB disponible, la tensión cae por debajo del umbral del detector (~2,4 V). Con una línea de log antes de `WiFi.mode()` se vio que el reinicio ocurre **adentro** de esa llamada, antes de que se pueda bajar la potencia de transmisión: reducirla (`WIFI_POWER_8_5dBm`) no alcanza para evitarlo.

#### Solución
- **Hardware (resuelto el 2026-11-04):** se cambió el cable micro-USB por otro de mejor calidad y el WiFi arranca sin brownout. Si vuelve a pasar, la alternativa es alimentar la placa por el jack (7–12 V). No se desactiva el detector de brownout: con la tensión tan baja la ESP32 puede corromper la flash.
- **En el firmware:** si el reinicio anterior fue por brownout (`esp_reset_reason() == ESP_RST_BROWNOUT`), la placa arranca **sin WiFi**, lo avisa por serie y funciona como nodo IR normal. RESET reintenta el WiFi. Así no queda en un bucle.
- La potencia de TX del WiFi queda en 8,5 dBm (alcanza para un celular a pocos metros y emite menos cerca del receptor IR).

Con la placa arrancada sin WiFi, el firmware nuevo dio en el triángulo C → A 10/10 (0 reintentos) y A → C 5/5 strings (goodput 2,05 B/s), igual que la versión anterior.

#### Validación con el cable nuevo (2026-11-04)
- `T 1 10` desde C con la terminal web abierta en un celular: 10/10, 0 reintentos, 28 905 ms (sin WiFi: 28 903 ms). Ninguna línea perdida en la página.
- **E12 preliminar** (A → C en el triángulo a distancia corta, `T 3 20` en modo contador). No reemplaza al E12 del plan, que va a la mitad del alcance máximo de E1:

  | Condición | PDR | Tramas recibidas por C | `rxErrors` en C | ACK perdidos C → A | Tiempo |
  |---|---|---|---|---|---|
  | WiFi apagado (`WIFI_ENABLED 0`) | 20/20 | 22/22 | 0 | 2/22 | 64,6 s |
  | WiFi encendido, sin clientes | 20/20 | 25/25 | 0 | 5/25 | 74,6 s |
  | Terminal web abierta | 20/20 | 24/24 | 0 | 4/24 | 71,8 s |

  La recepción IR de C no se ve afectada por el WiFi. Los ACK que emite C se perdieron algo más con WiFi, pero con 20 mensajes la diferencia no es significativa. Como el emisor IR de C se alimenta desde un GPIO de 3,3 V, en el E12 válido conviene medir también el sentido C → A y usar `n = 50`.
- Al apagar el WiFi del celular sin cerrar la página, el servidor no detectaba la desconexión del WebSocket. Se agregó un heartbeat (`enableHeartbeat(15000, 3000, 2)`), que lo corta en ~20 s, y líneas `[WEB]` cuando un dispositivo entra o sale del AP.

---

### 2.14 El Observador no Reconoce las Colisiones Sincronizadas

#### El Problema
En la primera corrida con GO (2026-12-04: `P 2 5` en A, `P 1 5` en B, `G 3` desde C), A y B arrancaron a la vez y sus dos primeros intentos colisionaron (`txRetries=2` en cada uno). C no mostró ninguna `[OBS] ERR` ni ninguna `nota=retx`: cada colisión apareció como 5 líneas `[OBS] SUELTO proto=0 addr=0x00 cmd=0x00` separadas ~168 ms, y al final `[LINK] 1>2` y `[LINK] 2>1` dieron `retx=0`, aunque los emisores informaban 2 reintentos cada uno. Esto no cumple dos criterios del paso 2 ([implementacion_nodo_maestro.md](implementacion_nodo_maestro.md)): "en contención aparecen `[OBS] ERR` o `retx`" y "los `retx` de `[LINK]` coinciden con `txRetries`".

#### Causa Raíz
- Con el GO, los dos emisores terminan el DIFS en el mismo milisegundo, los dos ven el canal libre y transmiten juntos. Los preámbulos se superponen y IRremote no decodifica ninguno como NEC `0xAA55` (da protocolo 0 o 2). Sin preámbulo, la librería nunca entra en la recepción de trama, así que no hay `ERR` posible: cada paquete NEC deformado que sigue llega como señal suelta. Las 5 líneas cada ~168 ms (paquete de 68 ms + gap de 100 ms) son el tren de paquetes de una trama de `len=2`.
- Como C nunca decodificó esos intentos, el tercero (el primero que escuchó bien) le parece un DATA nuevo. El observador solo puede contar como `retx` las retransmisiones de un DATA que **sí** escuchó.
- No es un problema del GO ni del CSMA/CA: la colisión del primer intento es lo esperable cuando dos nodos arrancan en el mismo instante, y el backoff tras el fallo la resolvió (las dos pruebas dieron 5/5).

#### Solución
- **En `node_C.ino`** (sin tocar la librería ni los tiempos): las señales sueltas separadas por menos de `IRETH_PKT_TIMEOUT_MS` (400 ms) forman una ráfaga. Si tiene 2 o más señales y no son todas iguales, o son indescifrables (`proto=0`), se informa como trama rota: `[OBS] ERR … motivo=sin_preambulo paquetes=N`, cuenta en `errores` y en la clave nueva `sin_preambulo` de `[CHAN-ERR]`, y sus señales dejan de contar como sueltas. Las `SUELTO` se siguen imprimiendo una por paquete; el `ERR` llega ~400 ms después de la última. Un control remoto con la tecla apretada repite siempre la misma señal y sigue saliendo como `SUELTO`.
- **En la documentación:** [interfaz_serie.md](interfaz_serie.md#4-observador-del-canal-solo-c) aclara que `retx` cuenta solo las retransmisiones de tramas que C decodificó. El criterio del plan pasó a ser: con contención entre dos emisores, Σ `txRetries` ≈ Σ `retx` + 2 × `sin_preambulo`.

#### Validación (2026-12-04, misma corrida repetida)
- Las tres colisiones salieron como `[OBS] ERR motivo=sin_preambulo paquetes=5`, con `dur=741`/`742` (lo mismo que una trama de `len=2`). Una de ellas traía una señal decodificada por error como LG (`proto=6`) y se agrupó igual.
- `O`: `errores=3 sueltos=0`, `sin_preambulo=3`. A y B: `txRetries=3` cada uno = 6 = 2 × 3. Las dos pruebas dieron 5/5.
- Control remoto Samsung (`proto=19`) apuntado a C: una tecla corta dio 1 `SUELTO` y una tecla apretada ~3 s dio 32 `SUELTO` iguales cada 108 ms. Ningún `ERR`, `sin_preambulo` siguió en 3, ningún `PERDIDOS`.
- Log: [`pruebas/2026-12-04/sesion_arreglos_observador.log`](../pruebas/2026-12-04/sesion_arreglos_observador.log).

---

## 3. Features y Comportamientos Validados en los Logs

A través de las pruebas en consola serie, se validaron formalmente las siguientes propiedades del stack:

| Capa / Mecanismo | Comportamiento Comprobado |
|---|---|
| **Estructuración de Trama (Framing)** | Ensamblado y desensamblado de tramas con preámbulo de sincronización `0xAA55`, direccionamiento, longitud, carga útil y delimitador de fin de trama `0xEE`. |
| **Control de Integridad (FCS / Checksum)** | Cálculo y validación de Checksum XOR de extremo a extremo. Los paquetes corruptos son descartados inmediatamente sin procesar. |
| **Filtrado MAC (Address Filtering)** | Los nodos rechazan silenciosamente tramas dirigidas a otras direcciones unicast (ej: el Nodo 2 ignorando tramas dirigidas a `0x3`). |
| **Soporte Unicast y Broadcast** | Difusión dirigida a un nodo específico (con requerimiento de ACK) y difusión masiva a `0xF` (sin ACK, con 3 copias por trama y descarte de las repetidas en el receptor). |
| **Stop-and-Wait ARQ** | El transmisor retiene el flujo de la aplicación hasta recibir la confirmación positiva (ACK) referenciada con el mismo número de secuencia (`seq`). |
| **Retransmisión por Pérdida (Retries)** | Ante la ausencia de ACK (por interferencia o pérdida de paquete), el emisor retransmite automáticamente hasta `MAX_RETRY=5` intentos. |
| **Deduplicación de Secuencia** | Descarte de tramas duplicadas ante pérdida de ACK en el canal de retorno, evitando corrupción del flujo de datos superior. |
| **Fragmentación y Reensamblado (MTU)** | Segmentación de strings de hasta 96 bytes en fragmentos de 6 bytes con encabezado `CONT`/`END` + ID de mensaje + índice. Reensamblado por nodo origen, con descarte de mensajes incompletos. |
| **CSMA/CA completo** | Backoff exponencial tras fallo, NAV para proteger el ACK, bit More Fragments y cesión del canal al terminar cada mensaje (ver 2.10 a 2.12). |
| **Detección de Nodo Inalcanzable** | Tras agotar los reintentos hacia un nodo apagado, el stack aborta la transacción y notifica el error a la capa de aplicación. |

---

## 4. Análisis Forense de los Logs Reales Obtenidos

A continuación se analizan los eventos exactos capturados en la sesión de pruebas:

### Caso A: Transmisión Unicast Exitosa (Nodo 1 ➔ Nodo 2)
```text
[APP] TX → dst=0x2 contador=0
[IRETH] TX: dst=0x2 seq=0 len=2 intento=1
[DEBUG TX] Preamble detectado mientras esperaba ACK
[IRETH] ACK recibido. TX exitoso
```
* **Explicación:** El Nodo 1 envía secuencia 0 al Nodo 2. El Nodo 2 recibe la trama en tiempo y forma, responde el ACK tras el SIFS. El Nodo 1 detecta el preámbulo de retorno, valida que el ACK corresponde a `seq=0` y confirma la entrega en el primer intento.

---

### Caso B: Recuperación Automática por Pérdida de Trama (Stop-and-Wait ARQ)
```text
[APP] TX → dst=0x2 contador=3
[IRETH] TX: dst=0x2 seq=3 len=2 intento=1
[IRETH] Sin ACK (timeout). Reintento 1
[IRETH] TX: dst=0x2 seq=3 len=2 intento=2
[DEBUG TX] Preamble detectado mientras esperaba ACK
[IRETH] ACK recibido. TX exitoso
```
Simultáneamente en el receptor (Nodo 2):
```text
[DEBUG RX] proto=7 raw=0xAA5555AA addr=0xAA cmd=0x55
[IRETH] Timeout esperando checksum pkt
[DEBUG RX] proto=7 raw=0xAA5555AA addr=0xAA cmd=0x55
[IRETH] Frame recibido: src=0x1 dst=0x2 type=0 seq=3 len=2
[IRETH] Enviando ACK seq=3 a dst=0x1
[APP] RX ← src=0x1 seq=3 len=2 cmd=0x3 data=0x3
```
* **Explicación:** En el intento 1, un pulso del paquete final de checksum no llegó al receptor (`Timeout esperando checksum pkt`). El receptor descartó la trama dañada y **no emitió ACK**. El transmisor agotó el timeout de espera y disparó el **intento 2**. El intento 2 entró limpio, el receptor envió el ACK y la transmisión concluyó con éxito transparente para la aplicación.

---

### Caso C: Filtrado de Direcciones y Nodo Inalcanzable (Nodo 1 ➔ Nodo 3)
```text
[APP] TX → dst=0x3 contador=4
[IRETH] TX: dst=0x3 seq=4 len=2 intento=1
[IRETH] Sin ACK (timeout). Reintento 1
... (reintentos 2 al 5) ...
[IRETH] ERROR: Max reintentos alcanzados. TX fallido
```
Simultáneamente en el Nodo 2 (oyente del canal):
```text
[DEBUG RX] proto=7 raw=0xAA5555AA addr=0xAA cmd=0x55
[IRETH] Frame para otro nodo (dst=0x3), ignorando
```
* **Explicación:** Como el medio es un éter inalámbrico compartido, el Nodo 2 capturó todas las transmisiones del Nodo 1 hacia el Nodo 3. Al inspeccionar el encabezado de capa 2 y comprobar que la dirección destino (`0x3`) no coincide con la propia (`0x2`), descartó el paquete sin responder ACK. Como el Nodo 3 no estaba conectado, el transmisor reintentó 5 veces y abortó correctamente.

---

## 5. Validación en Hardware (2026-10-25)

Tres nodos (A = Uno 0x1, B = Uno 0x2, C = ESP32 0x3) en triángulo, a distancia muy corta y mirándose entre sí: es el **caso ideal**, para depurar el protocolo y no para caracterizar el canal. Las pruebas se hicieron con el comando `T <d> <n>` y los contadores de `S`. Los logs completos están en [`pruebas/2026-10-25/`](../pruebas/2026-10-25/).

### Regresión con la versión final

| Prueba | Mensajes | Entregados | Tramas emitidas | Reintentos | Tiempo | Goodput |
|---|---|---|---|---|---|---|
| Unicast contador A→B | 10 × 1 B | 10/10 | 14 | 4 | 41,4 s | 0,24 B/s |
| Unicast string A→C | 5 × 16 B | 5/5 | 15 | 0 | 39,7 s | 2,02 B/s |
| Broadcast string desde A | 5 × 16 B | 5/5 en B y en C | 45 (15 × 3 copias) | — | 73,0 s | 1,10 B/s |
| Ráfaga `A` (broadcast + unicast a B y a C) | 4 recepciones | 4/4 | — | — | 29,9 s | — |
| Contención: B→A y C→A simultáneos | 5 + 5 strings (18 y 20 B) | **10/10** | 16 + 21 | 1 + 1 | 79–89 s | 1,13 B/s por nodo |

**Observaciones**
- En broadcast, B recibió 44 de las 45 copias y C las 45. La repetición absorbió la pérdida.
- En contención, los turnos se alternaron estrictamente (B, C, B, C…) gracias a la cesión del canal.
- El goodput del contador (1 byte por trama) muestra que el costo fijo domina: cada trama dura más de 1 s aunque lleve un solo byte útil.
- `deferrals` también cuenta las esperas por cesión propia del canal (1 por mensaje), por eso no es cero aunque no haya contención.

---

## 6. Validación en Hardware del Monitor del Canal y el GO (2026-12-04)

Pasos 2 y 3 de [implementacion_nodo_maestro.md](implementacion_nodo_maestro.md), con el firmware del commit `0cb6572` (rama `feature/nodo-maestro`) en los tres nodos. Mismo triángulo a distancia corta que en la sección 5. A = COM10, B = COM5, C = COM13 (identificados por número de serie USB y banner). Log completo: [`pruebas/2026-12-04/sesion_monitor_y_go.log`](../pruebas/2026-12-04/sesion_monitor_y_go.log) (tiempos de la PC en segundos) y [`arranque_C.log`](../pruebas/2026-12-04/arranque_C.log).

### Flasheo y arranque

- A: 26 172 B (81 %), RAM libre 1109 B; B: 26 178 B (81 %), RAM libre 1109 B. avrdude verificó la flash. C: 990 886 B (75 %), RAM estática 84 960 B, escrita a 115200 baud con IO0–GND y verificada (`Hash of data verified`) en los cuatro segmentos. Detalle en [registro_flasheo.md](registro_flasheo.md).
- Los tres arrancan con su banner y sin errores. C: `boot:0x13 SPI_FAST_FLASH_BOOT` (no quedó en modo descarga), tarea IR en core 1, sin brownout, `[WEB] AP "IREthernet-C" listo en http://192.168.4.1`.
- Página `http://192.168.4.1` abierta en un celular conectado al AP (`192.168.4.2`): las líneas llegan en vivo sin recargar. Quedó conectado toda la sesión, sin líneas perdidas.

### Resultados

| Verificación | Esperado | Resultado | |
|---|---|---|---|
| `P 2 5` en A, `P 1 5` en B, `G 3` en C | A y B con `[GO] … corrida=armada` y `[TEST] inicio … t_go_ms≈3000` | Los dos recibieron la copia 0; `t_go_ms=3000` en A y en B; `[TEST] inicio` a 20 ms de diferencia (reloj de la PC) | ✅ |
| Entregas de esa corrida | Todo entregado | A → B 5/5 (7 tramas, 2 reintentos, 24,7 s); B → A 5/5 (7 tramas, 2 reintentos, 26,8 s) | ✅ |
| C coherente con A y B | `[LINK] 1>2` y `2>1` con `data=5 ack=5`; `retx` = `txRetries` | `data=5 ack=5 lat_ack_ms≈803` en los dos enlaces y `3>F` con el GO, pero `retx=0` contra 2 + 2 reintentos: las colisiones salieron como 10 `SUELTO`. **Arreglado:** ahora salen como `ERR motivo=sin_preambulo` y la cuenta cierra (ver [2.14](#214-el-observador-no-reconoce-las-colisiones-sincronizadas)) | ❌ → ✅ |
| `T 2 5` desde A, C sin transmitir | 5 DATA `nota=nueva` + 5 ACK `nota=ack`; `[LINK] 1>2 data=5 ack=5` | Exacto; `retx=0` = `txRetries=0` de A; `ocupado_pct=35.1` cierra con las duraciones | ✅ |
| `T 1 10` desde C con la página abierta | Como en el paso 1: 10/10, 0 reintentos, 28 905 ms | 10/10, 1 reintento, 31 968 ms. A perdió un paquete de payload (`Timeout en payload pkt`); B decodificó la misma trama, así que no es un problema de cómo emite C. El observador marcó la retransmisión como `retx` | ✅ con observación |
| `O`, `O 0`, `O 1` en C | Resumen; apaga y prende las `[OBS]` | `O` imprime `[CHAN]`, `[CHAN-ERR]` y un `[LINK]` por enlace. Con `O 0`, un GO de A no imprimió ninguna `[OBS]` pero se contó (`rx` 20 → 23, `[LINK] 1>F` nuevo). Con `O 1` vuelven | ✅ |
| Calibrar `IRETH_BCAST_EXTRA_MS` | Período entre copias ≈ 1060 ms (`len=2`) | Medido con los `t` de C: 1059 ms con C como emisora y 1062 ms con B. **`IRETH_BCAST_EXTRA_MS = 0` queda como está** | ✅ |
| GO sin pruebas armadas | Solo `[GO] … corrida=ninguna` | En los tres nodos, con GO emitido por A y por B | ✅ |
| `X` | Desarma; sin nada armado avisa | `[TEST] corrida armada cancelada` / `[APP] No hay corrida armada`; un GO posterior da `corrida=ninguna` | ✅ |
| `[OBS] PERDIDOS` | Ninguna | Ninguna en toda la sesión (719 líneas) | ✅ |

**Pendientes** (requieren acción física o una corrida más larga): tapar un receptor durante la primera copia del GO, y repetir la contención de la sección 5 con GO (`P 1 5` en B y en C con strings, `G 3` en A).

### Observaciones

- **El GO sincroniza tan bien que garantiza una colisión en el primer intento:** los dos emisores ven el canal libre en el mismo instante y transmiten juntos (no hay backoff antes del primer intento). El backoff tras el fallo la resuelve. Hay que tenerlo en cuenta al interpretar E7: con GO, las primeras tramas de cada nodo siempre chocan.
- **Contadores del receptor en contención:** el `[APPSTATS]` que A imprime con su `[TEST] fin` dio `dataRx=4`, porque el último mensaje de B llegó 2 s después de que A terminara (se procesó igual). Para la planilla, leer los contadores de recepción con `S` cuando terminaron **todos** los emisores.
- **`[OBS] TX` arranca 100 ms antes del preámbulo:** en `sendFrame()`, el `startMs` del observador se toma antes de la pausa inicial de `IRETH_INTER_PKT_MS`. Por eso las tramas propias de C dan `dur=839` y las mismas tramas escuchadas `dur≈740`, y `propio_pct` sale sobreestimado. **Arreglado:** `startMs` se toma después de esa pausa (dentro de `#ifdef IRETH_OBSERVER`: los `.hex` de A y B dieron el mismo hash). Ahora las `[OBS] TX` dan `dur=740`, igual que las tramas escuchadas.
- **Línea `[WEB]` intercalada en el menú:** al arrancar, `[WEB] Encendiendo WiFi...` (core 0) salió en medio de una línea del menú (`B → broadcast[WEB] Encendiendo WiFi...`). Es cosmético, pero un frontend que procese líneas la lee mal. **Arreglado:** `webLog()` espera (hasta 100 ms, la espera es de la tarea web y nunca de la IR) a que la tarea IR termine la línea en curso y escribe la suya en una sola llamada al UART. Al arrancar, la línea sale ahora entera entre dos líneas del menú.
- La latencia DATA → ACK que mide C es muy estable: 802–805 ms (811 ms cuando el ACK es para C).

## 7. Prueba en hardware de las interfaces web (2026-12-04)

Rama `mejoras-back-front`: monitor del canal nuevo en C (`INDEX_HTML`, fuente en
[panel_monitoreo_preview.html](../frontend/panel_monitoreo_preview.html)) y terminal Web Serial
([terminal_nodo.html](../frontend/terminal_nodo.html) + [abrir_terminales.bat](../frontend/abrir_terminales.bat)),
revisados y corregidos antes de la prueba. Flasheo de C en
[registro_flasheo.md](registro_flasheo.md). Log: `pruebas/2026-12-04/sesion_monitor_web_1.log`.

### Monitor del canal (celular en `http://192.168.4.1`)

Corrida `P 2 5` en A, `P 1 5` en B, `G 3` en A, después `O` en C.

| Verificación | Esperado | Resultado | |
|---|---|---|---|
| Página nueva servida por C | Carga y se conecta sola | Carga, punto verde, recibe el historial al conectarse | ✅ |
| Corrida con GO | Todo entregado | A → B 5/5 (6 tramas, 1 reintento por ACK perdido); B → A 5/5 (7 tramas, 2 reintentos); `t_go_ms=3000` en los dos | ✅ |
| C contra emisores | `retx` = `txRetries` | `[LINK] 1>2 retx=1 ack_perdido=1`, `2>1 retx=2`; sin colisiones; `ocupado_pct=16.6`, `rx=27` | ✅ |
| Página contra `O` de C | Mismos números | Ocupación 16,6 %, 27 tramas, 0 colisiones, latencia 803 ms, Jain 1,000, retx por enlace: igual en el celular | ✅ |
| p_rt y éxito por enlace | Como los emisores: 10/13, A → B 5/6, B → A 5/7 | Daba 11/13 y A → B 100 %: contaba el ACK que C vio pero A no recibió. **Arreglado:** se descuentan los `ack_perdido`; ahora 76,9 %, 83,3 % y 71,4 %, y reintentos por trama 0,30 (= 3/10) | ❌ → ✅ |
| S frente a G | S < G si hubo reintentos | Daba S = G = 0,11: S sumaba todas las tramas válidas. **Arreglado:** S solo suma los intentos que el emisor dio por buenos (ACK menos ACK perdidos, más broadcast nuevos): S 0,07, G 0,11 | ❌ → ✅ |
| Ocupación con el canal quieto | Baja de a poco, como el `O` de C | Quedaba fija en 16,6 % y saltaba a 12,7 % al volver a la página (el celular se reconectó). La ventana sigue corriendo, así que el valor nuevo era correcto; el viejo estaba congelado porque el reloj de la página solo avanzaba con cada línea. **Arreglado:** el reloj de C se estima entre líneas y la ocupación baja sola | ❌ → ✅ |

### Terminal por USB (`abrir_terminales.bat`)

| Verificación | Resultado | |
|---|---|---|
| Una pestaña por placa, cada una con su identidad (A, B, C) | Sí | ✅ |
| C no se reinicia al abrir el puerto desde el navegador | Sin reinicio; el celular siguió conectado | ✅ |
| B sigue siendo B después de recibir un string de A (`De nodo 0x1`) | Sí (antes se confundía con A) | ✅ |
| `P` en A y B, `G` en A desde los botones | Corrida completa | ✅ |
| CSV de corridas | Se descarga | ✅ |

### Observaciones

- La ocupación, G y S del monitor se miden sobre la ventana desde el último `R`, igual
  que el `[CHAN]` de C: el tiempo quieto después de una corrida las diluye. Para
  comparar corridas, `R` en C antes de cada una y leer (o **Guardar corrida**) al terminar.
- El preprocesador de Arduino cuenta las comillas dobles dentro de `INDEX_HTML`: una
  comilla suelta en el JS hizo que tomara funciones de JS como C++ y la compilación
  falló. Anotado en [interfaz_serie.md](interfaz_serie.md#5-nodo-c-por-wifi-monitor-del-canal).
