# Hardware — IREthernet 2026

## Inventario de componentes

| Componente | Cantidad | Notas |
|------------|----------|-------|
<<<<<<< HEAD
| Arduino Uno | 2 | ATmega328P. Nodos A (`0x1`) y B (`0x2`) |
| ESP32 Wemos D1 R32 | 1 | Form factor Arduino Uno. Nodo C (`0x3`) |
| Módulo emisor IR (3 pines) | 3 | LED IR 940 nm, activo en HIGH. Patas `S`, `[medio]` (VCC), `-` (GND) |
| Módulo receptor IR (3 pines) | 3 | Tipo VS1838B, señal activa en LOW. Patas `Y` (señal), `R` (VCC), `G` (GND) |

Los tres nodos son **genéricos**: corren el mismo firmware y solo cambia `MY_ADDR`.
El diseño original preveía roles fijos (Monitor, Sensor con DHT11 y LDR, Actuador con
relay), pero eso no se implementó. Esos componentes no se usan.

---

## Módulos IR de 3 pines: conexión directa a pines consecutivos

Los módulos se clavan directamente en los headers de la placa, sin protoboard ni cables.
Las dos patas de alimentación caen en GPIO que el firmware configura como fuente:

- Un pin `OUTPUT HIGH` hace de VCC (5 V en el Uno, 3,3 V en la ESP32).
- Un pin `OUTPUT LOW` hace de GND.
- El tercer pin lleva la señal IR (TX o RX).

```cpp
// En setup(), macro SETUP_SIMULATED_POWER() de cada sketch:
pinMode(TX_VCC_PIN, OUTPUT); digitalWrite(TX_VCC_PIN, HIGH);
pinMode(TX_GND_PIN, OUTPUT); digitalWrite(TX_GND_PIN, LOW);
pinMode(RX_VCC_PIN, OUTPUT); digitalWrite(RX_VCC_PIN, HIGH);
pinMode(RX_GND_PIN, OUTPUT); digitalWrite(RX_GND_PIN, LOW);
```

El orden de las patas varía entre fabricantes: hay que leer la serigrafía del módulo y
verificar que la señal caiga en el pin de señal y que VCC y GND no queden invertidos
(ver [bitácora 2.3](bitacora.md#23-alimentación-simulada-directa-sin-jumpers-y-polaridad)).

---

## Nodos A y B: Arduino Uno

| Pin | Función | Configuración |
|-----|---------|---------------|
| D3  | TX IR: señal del emisor (`S`) | `IrSender` (OC2B, Timer2) |
| D4  | TX IR: VCC (`[medio]`) | `OUTPUT HIGH` |
| D5  | TX IR: GND (`-`) | `OUTPUT LOW` |
| D8  | RX IR: señal del receptor (`Y`) | `IrReceiver` |
| D9  | RX IR: VCC (`R`) | `OUTPUT HIGH` |
| D10 | RX IR: GND (`G`) | `OUTPUT LOW` |

### Por qué D3 para TX

IRremote genera la portadora de **38 kHz** con el **Timer2** del ATmega328P. En el Uno,
la librería saca el PWM siempre por **OC2B = D3**, sin importar el pin que se le pase a
`IrSender.begin()`. Con el emisor en D11 (diseño original) no salía la portadora (ver
[bitácora 2.2](bitacora.md#22-capa-física-el-mito-del-pin-d11-y-el-hardware-timer2)).

El receptor no necesita un pin de interrupción externa: IRremote muestrea la entrada con
un timer, así que D8 funciona.

---

## Nodo C: ESP32 Wemos D1 R32

Mismo esquema que los Uno: los dos módulos se alimentan desde GPIO, en dos bloques de
tres pines consecutivos del header digital.

| GPIO | Función | Configuración |
|------|---------|---------------|
| IO26 | TX IR: GND (`-`) | `OUTPUT LOW` |
| IO25 | TX IR: VCC (`[medio]`) | `OUTPUT HIGH` |
| IO17 | TX IR: señal del emisor (`S`) | `IrSender` (RMT) |
| IO16 | RX IR: señal del receptor (`Y`) | `IrReceiver` |
| IO27 | RX IR: VCC (`R`) | `OUTPUT HIGH` |
| IO14 | RX IR: GND (`G`) | `OUTPUT LOW` |

Al arrancar, el firmware lo confirma en el banner:
`[IRETH] Iniciado. addr=0x3 sendPin=17 recvPin=16`.

> [!WARNING]
> Los GPIO de la ESP32 trabajan a **3,3 V** y se recomienda no pasar de ~20 mA por pin
> (máximo absoluto 40 mA). El receptor consume ~1 mA. El emisor, alimentado desde IO25,
> enciende el LED con 3,3 V en lugar de 5 V: funciona (validado en las pruebas del
> 2026-10-25), pero es esperable que **emita con menos alcance** que un Uno. Esto se
> verifica en el escenario E1 del [plan de pruebas](plan_pruebas.md). Si el alcance no
> alcanza, la alternativa es alimentar el emisor desde el pin **5V** de la placa con
> cables y dejar en IO17 solo la señal.
=======
| ESP32 Wemos D1 R32 | 1 | Form factor Arduino Uno |
| Arduino Uno / Nano | 2 | ATmega328P |
| Módulo emisor IR (3 pines) | 3 | LED IR 940 nm, activo en HIGH |
| Módulo receptor IR (3 pines) | 3 | Típico VS1838B o TSOP4838, señal activa en LOW |

---

## Arquitectura de la red

Los **3 nodos son funcionalmente idénticos**: cada uno puede emitir y recibir
frames en cualquier momento. La única diferencia entre ellos es la dirección
asignada (`MY_ADDR`) y la plataforma de hardware (Arduino vs ESP32).

| Nodo | MCU | Dirección | Sketch |
|------|-----|-----------|--------|
| A | Arduino Uno/Nano | `0x1` | `node_A/node_A.ino` |
| B | Arduino Uno/Nano | `0x2` | `node_B/node_B.ino` |
| C | ESP32 Wemos D1 R32 | `0x3` | `node_C/node_C.ino` |

---

## Módulos IR de 3 pines — conexión directa sin jumpers

Los módulos tienen 3 patitas. En lugar de cablear cada módulo a los rieles de
alimentación de la protoboard, se conectan **directamente a 3 pines GPIO
consecutivos** del microcontrolador:

- Un pin configurado `OUTPUT LOW` → actúa como **GND simulado**
- Un pin configurado `OUTPUT HIGH` → actúa como **VCC simulado** (~5V en Arduino, ~3.3V en ESP32)
- El tercer pin → **señal IR** real (TX o RX)

```cpp
// En setup() de cada sketch:
SETUP_SIMULATED_POWER();  // activa los pines de alimentación simulada
```

### Identificar el pinout del módulo

Buscar la serigrafía en el PCB. Si al insertarlo la señal no cae en el GPIO
correcto, **girar el módulo 180°**. Lo importante es que el pin de señal
coincida con el GPIO correspondiente.

---

## Nodos A y B — Arduino Uno / Nano

### Pinout (según `node_A.ino` / `node_B.ino`)

| Pin Arduino | Función | Configuración |
|-------------|---------|---------------|
| D3 | TX IR — Señal emisor | `IrSender` (señal de modulación) |
| D4 | TX IR — VCC simulado | `OUTPUT HIGH` |
| D5 | TX IR — GND simulado | `OUTPUT LOW` |
| D8 | RX IR — Señal receptor | `IrReceiver` |
| D9 | RX IR — VCC simulado | `OUTPUT HIGH` |
| D10 | RX IR — GND simulado | `OUTPUT LOW` |

### Esquema de conexión

```
Emisor IR (bloque D3-D4-D5):
  D3 → Señal (S / DAT)
  D4 → VCC  (OUTPUT HIGH)
  D5 → GND  (OUTPUT LOW)

Receptor IR (bloque D8-D9-D10):
  D8  → Señal (Y / OUT)
  D9  → VCC  (OUTPUT HIGH)
  D10 → GND  (OUTPUT LOW)
```

> [!NOTE]
> Los pines exactos están definidos como `#define` al inicio de cada sketch.
> Si necesitás cambiar algún pin, solo hay que modificar esos defines y
> respetar las restricciones de hardware (ej: pin TX debe soportar PWM/timer
> para la portadora de 38 kHz).

---

## Nodo C — ESP32 Wemos D1 R32

El ESP32 también usa la técnica de alimentación simulada por GPIO. Aunque los
GPIO del ESP32 entregan menos corriente que los del Arduino (~12 mA vs ~40 mA),
en la práctica funciona para los módulos IR usados en este proyecto.

### Pinout (según `node_C.ino`)

| GPIO ESP32 | Función | Configuración |
|------------|---------|---------------|
| IO17 | TX IR — Señal emisor | `IrSender` (RMT) |
| IO25 | TX IR — VCC simulado | `OUTPUT HIGH` |
| IO26 | TX IR — GND simulado | `OUTPUT LOW` |
| IO16 | RX IR — Señal receptor | `IrReceiver` (RMT) |
| IO27 | RX IR — VCC simulado | `OUTPUT HIGH` |
| IO14 | RX IR — GND simulado | `OUTPUT LOW` |

### Esquema de conexión

```
Emisor IR (bloque IO26-IO25-IO17):
  IO26 → GND  (OUTPUT LOW)
  IO25 → VCC  (OUTPUT HIGH)
  IO17 → Señal (DAT)

Receptor IR (bloque IO16-IO27-IO14):
  IO16 → GND  (OUTPUT LOW) (*)
  IO27 → VCC  (OUTPUT HIGH)
  IO14 → Señal (OUT)
```

> [!NOTE]
> (*) En el código, `RX_GND_PIN` es IO14 y `IR_RECV_PIN` es IO16. La
> asignación de qué pata del módulo va a qué GPIO depende de la orientación
> física del módulo al clavarlo. Verificar contra la serigrafía del módulo.
>>>>>>> catedra/main

---

## Diagrama de red IR

```
      ┌──────────────────────────────────────┐
<<<<<<< HEAD
      │          Canal IR (broadcast)        │
      │    (todos ven todos los mensajes)    │
      └──────────────────────────────────────┘
              ↑            ↑            ↑
         TX/RX IR      TX/RX IR     TX/RX IR
              │            │            │
    ┌─────────┴──┐  ┌──────┴─────┐  ┌───┴────────┐
    │ Nodo A     │  │ Nodo B     │  │ Nodo C     │
    │ Arduino Uno│  │ Arduino Uno│  │ ESP32      │
    │ addr: 0x1  │  │ addr: 0x2  │  │ addr: 0x3  │
    └────────────┘  └────────────┘  └────────────┘
=======
      │          Canal IR (broadcast)         │
      │    (todos ven todos los mensajes)     │
      └──────────────────────────────────────┘
              ↑            ↑           ↑
         TX/RX IR      TX/RX IR    TX/RX IR
              │            │           │
    ┌─────────┴──┐  ┌──────┴──┐  ┌────┴────────┐
    │ Nodo A     │  │ Nodo B  │  │ Nodo C      │
    │ Arduino    │  │ Arduino │  │ ESP32       │
    │ addr: 0x1  │  │addr:0x2 │  │ addr: 0x3  │
    └────────────┘  └─────────┘  └─────────────┘
>>>>>>> catedra/main
```

---

## Notas sobre el medio IR

<<<<<<< HEAD
- **Alcance:** todavía no medido. Las pruebas del 2026-10-25 se hicieron con los nodos a
  distancia muy corta y mirándose entre sí. La caracterización es el escenario E1.
- **Interferencias:** la luz solar directa y las lámparas fluorescentes generan ruido en
  38 kHz. Conviene probar en un ambiente controlado (escenario E5).
- **Half-duplex:** un nodo no puede emitir y recibir al mismo tiempo. CSMA/CA escucha el
  canal antes de transmitir y el NAV lo reserva mientras dura el ACK.
- **Velocidad:** cada paquete NEC dura ~67 ms y entre paquetes hay 100 ms de gap, es decir
  ~170 ms por paquete. Una trama lleva 4 paquetes fijos más uno cada 2 bytes de payload:
  una trama DATA con 8 bytes (8 paquetes) dura **~1,4 s** y un ACK (4 paquetes) ~0,7 s.
  El goodput medido en unicast con strings es **~2 B/s** (ver
  [protocol.md](protocol.md#timing) y [bitácora, sección 5](bitacora.md)).
=======
- **Alcance efectivo:** 50–100 cm en condiciones normales de interior con alineación directa.
  Con reflexión en superficies blancas puede extenderse, pero la confiabilidad baja.
- **Interferencias:** luz solar directa y lámparas fluorescentes generan ruido en 38 kHz.
  Recomendado hacer pruebas en ambiente controlado o con los módulos apuntados entre sí.
- **Half-duplex:** un nodo no puede emitir y recibir simultáneamente. El protocolo CSMA/CA
  maneja esto con períodos de escucha antes de transmitir.
- **Velocidad:** cada paquete NEC tarda ~67 ms. Una trama IREthernet de 4 bytes de payload
  ocupa ~5 paquetes NEC ≈ 400–600 ms totales (incluyendo gaps entre paquetes).
>>>>>>> catedra/main
