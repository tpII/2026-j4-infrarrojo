# Hardware — IREthernet 2026

## Inventario de componentes

| Componente | Cantidad | Notas |
|------------|----------|-------|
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

---

## Diagrama de red IR

```
      ┌──────────────────────────────────────┐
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
```

---

## Notas sobre el medio IR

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
