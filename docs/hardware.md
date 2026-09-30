# Hardware — IREthernet 2026

## Inventario de componentes

| Componente | Cantidad | Notas |
|------------|----------|-------|
| ESP32 Wemos D1 R32 | 1 | Form factor Arduino Uno |
| Arduino Uno / Nano | 2 | ATmega328P |
| Módulo emisor IR (3 pines) | 3 | LED IR 940 nm, activo en HIGH |
| Módulo receptor IR (3 pines) | 3 | Típico VS1838B o TSOP4838, señal activa en LOW |
| Sensor DHT11 | 1 | Temperatura + Humedad, para nodo Sensor |
| LDR + resistencia 10 kΩ | 1 | Divisor de tensión, para nodo Sensor |
| Relay 5V | 1 | Para nodo Actuador |

---

## Módulos IR de 3 pines — conexión directa a pines consecutivos

Los módulos tienen 3 patitas: **S (señal), - (GND), + (VCC)**.  
En lugar de usar los rieles de alimentación de la protoboard, se pueden conectar  
directamente a **3 pines GPIO consecutivos del Arduino**:

- Un pin configurado `OUTPUT HIGH` → actúa como VCC simulado (~5V en Arduino Uno)
- Un pin configurado `OUTPUT LOW` → actúa como GND simulado
- El tercer pin → señal IR real (TX o RX)

```cpp
// Agregar en setup() para activar alimentación simulada de los módulos:
pinMode(RX_VCC_PIN, OUTPUT); digitalWrite(RX_VCC_PIN, HIGH);
pinMode(RX_GND_PIN, OUTPUT); digitalWrite(RX_GND_PIN, LOW);
pinMode(TX_VCC_PIN, OUTPUT); digitalWrite(TX_VCC_PIN, HIGH);
pinMode(TX_GND_PIN, OUTPUT); digitalWrite(TX_GND_PIN, LOW);
```

### Identificar el pinout del módulo

Buscar la serigrafía en el PCB. El orden más común es **[S, -, +]** de izquierda a derecha:

```
  ┌──────────────────────┐
  │   S       -       +  │
  │ señal   GND     VCC  │
  └──────────────────────┘
```

Si al insertarlo la señal no cae en el GPIO correcto, girar el módulo 180°.  
Lo importante es que el pin de **señal** coincida con el GPIO correspondiente.

### Por qué D11 para TX (no D3) en Arduino Uno

IRremote genera la portadora de **38 kHz** con el **Timer2** del ATmega328P,  
que tiene dos salidas hardware válidas:

| Salida Timer2 | Pin Arduino | Estado en este diseño |
|---------------|-------------|----------------------|
| OC2B | **D3** | No disponible: D3 queda como GND/VCC simulado del bloque RX |
| OC2A | **D11** | Elegido: bloque propio sin superposición |

El módulo RX necesita señal en **D2** (INT0, único pin de interrupción externa en Uno).  
Su bloque de 3 pines ocupa `{D2, D3, D4}` — D3 queda fijo como VCC/GND simulado.  
Por eso TX usa **D11** (OC2A), con bloque `{D11, D12, D13}`. Sin conflicto. ✓

> [!NOTE]
> D13 tiene el LED integrado del Arduino. Al configurarlo HIGH (VCC simulado), ese LED
> quedará encendido permanentemente. Solo cosmético, no afecta el protocolo.

---

## Nodo Monitor — ESP32 Wemos D1 R32

### Pinout usado

| Pin físico (Wemos label) | GPIO ESP32 | Función IREthernet |
|--------------------------|------------|--------------------|
| TX2 / D10 | GPIO 17 | IR TX señal (emisor) |
| RX2 / D9  | GPIO 16 | IR RX señal (receptor) |
| GND | GND | GND módulos IR |
| 5V | — | VCC módulos IR |

> [!WARNING]
> Los GPIO del ESP32 entregan **~12 mA máximo** por pin (vs 40 mA en Arduino Uno).
> El receptor IR consume ~1 mA (OK), pero el emisor puede consumir 20–30 mA (excede el límite).
> **Para el ESP32:** conectar VCC y GND de los módulos a los pines físicos **5V y GND**
> del Wemos D1 R32. Solo usar GPIO para la señal IR.

### Esquema de conexión

```
Emisor IR:
  VCC  → Pin 5V del Wemos D1 R32
  GND  → Pin GND
  DATA → GPIO17 (TX2)

Receptor IR:
  VCC  → Pin 5V del Wemos D1 R32
  GND  → Pin GND
  DATA → GPIO16 (RX2)
```

---

## Nodo Sensor — Arduino Uno/Nano

### Pinout usado (módulos de 3 pines consecutivos)

| Pines Arduino | Módulo / Función | Configuración |
|---------------|------------------|---------------|
| D2 | RX IR — Señal receptor | `IrReceiver` (INT0) |
| D3 | RX IR — GND simulado | `OUTPUT LOW` |
| D4 | RX IR — VCC simulado | `OUTPUT HIGH` |
| D11 | TX IR — Señal emisor | `IrSender` (OC2A) |
| D12 | TX IR — GND simulado | `OUTPUT LOW` |
| D13 | TX IR — VCC simulado | `OUTPUT HIGH` |
| D7 | DHT11 DATA | Digital |
| A0 | LDR (divisor de tensión) | Analógico |

### Esquema de conexión

```
Receptor IR (bloque pines D2-D3-D4):
  Si módulo [S, -, +]: clavar directamente en D2, D3, D4
  Si módulo [+, -, S]: clavar invertido (D4=VCC, D3=GND, D2=señal)

Emisor IR (bloque pines D11-D12-D13):
  Si módulo [S, -, +]: clavar en D11, D12, D13
  Si módulo [+, -, S]: clavar invertido (D13=VCC, D12=GND, D11=señal)

DHT11:
  VCC  → 5V
  GND  → GND
  DATA → D7 (+ resistencia pull-up 10kΩ a VCC)

LDR (divisor de tensión a GND):
  ┌── 5V
  │
  ├── LDR ──┬── A0
            │
           10kΩ
            │
           GND
```

---

## Nodo Actuador — Arduino Uno/Nano

### Pinout usado (módulos de 3 pines consecutivos)

| Pines Arduino | Módulo / Función | Configuración |
|---------------|------------------|---------------|
| D2 | RX IR — Señal receptor | `IrReceiver` (INT0) |
| D3 | RX IR — GND simulado | `OUTPUT LOW` |
| D4 | RX IR — VCC simulado | `OUTPUT HIGH` |
| D11 | TX IR — Señal emisor | `IrSender` (OC2A) |
| D12 | TX IR — GND simulado | `OUTPUT LOW` |
| D13 | TX IR — VCC simulado | `OUTPUT HIGH` |
| D7 | Control relay (HIGH = activado) | `OUTPUT` |

### Esquema de conexión

```
Receptor IR (bloque D2-D3-D4): igual que Nodo Sensor
Emisor IR (bloque D11-D12-D13): igual que Nodo Sensor

Relay 5V:
  VCC  → 5V
  GND  → GND
  IN   → D7
```

> [!NOTE]
> Si el relay consume más de 40 mA (límite del pin Arduino), usar un transistor NPN (BC547 o similar)
> entre D7 y el IN del relay para amplificar la corriente.

---

## Diagrama de red IR

```
      ┌──────────────────────────────────────┐
      │          Canal IR (broadcast)         │
      │    (todos ven todos los mensajes)     │
      └──────────────────────────────────────┘
              ↑            ↑           ↑
         TX/RX IR      TX/RX IR    TX/RX IR
              │            │           │
    ┌─────────┴──┐  ┌──────┴──┐  ┌────┴────────┐
    │ ESP32      │  │ Arduino │  │ Arduino     │
    │ Monitor    │  │ Sensor  │  │ Actuador    │
    │ addr: 0x1  │  │addr:0x2 │  │ addr: 0x3  │
    └────────────┘  └─────────┘  └────────────┘
```

---

## Notas sobre el medio IR

- **Alcance efectivo:** 50–100 cm en condiciones normales de interior con alineación directa.
  Con reflexión en superficies blancas puede extenderse, pero la confiabilidad baja.
- **Interferencias:** luz solar directa y lámparas fluorescentes generan ruido en 38 kHz.
  Recomendado hacer pruebas en ambiente controlado o con los módulos apuntados entre sí.
- **Half-duplex:** un nodo no puede emitir y recibir simultáneamente. El protocolo CSMA/CA
  maneja esto con períodos de escucha antes de transmitir.
- **Velocidad:** cada paquete NEC tarda ~67 ms. Una trama IREthernet de 4 bytes de payload
  ocupa ~5 paquetes NEC ≈ 400–600 ms totales (incluyendo gaps entre paquetes).
