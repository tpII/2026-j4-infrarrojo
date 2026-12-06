<<<<<<< HEAD
# IREthernet — Protocolo de Acceso al Medio IR (2026)

> Continuación del proyecto *HMI sobre Infrarrojo* (2025-J1).  
> Esta iteración implementa un protocolo de **acceso al medio compartido** (CSMA/CA)  
=======
# Protocolo de Acceso al Medio IR

> Continuación del proyecto *HMI sobre Infrarrojo* (2025-J1).
> Esta iteración implementa un protocolo de **acceso al medio compartido** (CSMA/CA)
>>>>>>> catedra/main
> sobre canal infrarrojo, al estilo Ethernet, para una red de 3 nodos.

---

## Qué es esto

<<<<<<< HEAD
El proyecto del año anterior tenía arquitectura maestro-esclavo: el ESP32 iniciaba  
=======
El proyecto del año anterior tenía arquitectura maestro-esclavo: el ESP32 iniciaba
>>>>>>> catedra/main
siempre, los Arduinos solo respondían. No había acceso al medio compartido real.

Este año el objetivo es:

<<<<<<< HEAD
1. **3 nodos iguales** — cada uno tiene un emisor IR y un receptor IR.  
   Cualquier nodo puede iniciar una transmisión en cualquier momento.
2. **Trama propia ("IREthernet frame")** — transportada como secuencia de paquetes NEC.
3. **CSMA/CA** — Carrier Sense Multiple Access / Collision Avoidance:  
=======
1. **3 nodos iguales** — cada uno tiene un emisor IR y un receptor IR.
   Cualquier nodo puede iniciar una transmisión en cualquier momento.
2. **Trama propia ("IREthernet frame")** — transportada como secuencia de paquetes NEC.
3. **CSMA/CA** — Carrier Sense Multiple Access / Collision Avoidance:
>>>>>>> catedra/main
   escuchar antes de transmitir, backoff exponencial si el canal está ocupado.
4. **ACK de capa de enlace** — el receptor confirma cada frame recibido correctamente.
5. **Retransmisión automática** — hasta `MAX_RETRY=5` intentos con backoff creciente.

---

## Hardware

<<<<<<< HEAD
=======
Los 3 nodos son **funcionalmente idénticos** — cada uno tiene un emisor IR y un
receptor IR, y cualquiera puede iniciar una transmisión en cualquier momento.
La única diferencia es la dirección asignada y la plataforma de hardware.

>>>>>>> catedra/main
| Nodo | MCU | Dirección | Sketch |
|------|-----|-----------|--------|
| A | Arduino Uno/Nano | `0x1` | `node_A/node_A.ino` |
| B | Arduino Uno/Nano | `0x2` | `node_B/node_B.ino` |
| C | ESP32 Wemos D1 R32 | `0x3` | `node_C/node_C.ino` |

Cada nodo tiene:
- 1 módulo emisor IR de 3 pines → conectado directo a 3 pines GPIO consecutivos
- 1 módulo receptor IR de 3 pines → conectado directo a 3 pines GPIO consecutivos

<<<<<<< HEAD
Ver [`docs/hardware.md`](docs/hardware.md) para los pines exactos.
=======
Ver [`docs/hardware.md`](docs/hardware.md) para los pines exactos de cada plataforma.
>>>>>>> catedra/main

---

## Estructura

```
2026-J1-IREthernet/
├── README.md
├── docs/
│   ├── hardware.md          ← pinouts, conexiones, truco 3 pines
│   ├── protocol.md          ← especificación completa del protocolo
│   ├── arduino_ide_macos.md ← cómo instalar y configurar el entorno
│   └── red_auxiliar.md      ← red de medición auxiliar (roadmap futuro)
├── IREthernet/
│   ├── IREthernet.h         ← librería: API pública
│   └── IREthernet.cpp       ← librería: implementación CSMA/CA
├── node_A/
│   └── node_A.ino           ← Nodo 0x1 (Arduino) — genérico
├── node_B/
│   └── node_B.ino           ← Nodo 0x2 (Arduino) — genérico
└── node_C/
    └── node_C.ino           ← Nodo 0x3 (ESP32) — genérico
```

---

## Cómo usar

### 1. Instalar dependencia

```bash
# IRremote >= 4.3.0 via Arduino IDE Library Manager
```

### 2. Instalar la librería IREthernet

```bash
ln -s $(pwd)/IREthernet ~/Documents/Arduino/libraries/IREthernet
```

### 3. Cargar cada sketch en su MCU

| Sketch | Board en Arduino IDE |
|--------|---------------------|
<<<<<<< HEAD
| `node_A.ino` | Arduino Uno / Arduino Nano |
| `node_B.ino` | Arduino Uno / Arduino Nano |
=======
| `node_A.ino` | Arduino Uno |
| `node_B.ino` | Arduino Uno |
>>>>>>> catedra/main
| `node_C.ino` | WEMOS D1 R32 (o ESP32 Dev Module) |

### 4. Abrir 3 Serial Monitors a 115200 baud

Cada nodo acepta comandos:

```
B  → broadcast a todos
1  → unicast a nodo 0x1
2  → unicast a nodo 0x2
3  → unicast a nodo 0x3
A  → ráfaga de 3 frames (genera colisiones)
<<<<<<< HEAD
M <txt>   → setear un string a enviar (hasta 96 bytes, se fragmenta)
C         → borrar el string (vuelve al modo contador)
T <d> <n> → prueba: n mensajes a d (1/2/3/B), con resumen de entregas y goodput
P <d> <n> → armar una prueba sin arrancarla (arranca con un GO)
G [s]     → GO: las pruebas armadas de todos los nodos arrancan juntas en s segundos
X         → abortar la prueba en curso o desarmar la armada
S         → estadísticas del enlace y de la aplicación
R         → resetear estadísticas
O [0|1]   → solo nodo C: resumen del canal observado / apagar o prender líneas [OBS]
?  → menú
```

Formato completo de comandos y salidas: [`docs/interfaz_serie.md`](docs/interfaz_serie.md).

### 5. Qué observar en el log

```
[IRETH] Canal ocupado
[IRETH] Backoff 200 ms (CW=2)                   ← CSMA/CA en acción
=======
?  → menú
```

### 5. Qué observar en el log

```
[IRETH] Canal ocupado. Backoff 200 ms (CW=4)   ← CSMA/CA en acción
>>>>>>> catedra/main
[IRETH] TX: dst=0x2 seq=3 len=2 intento=1
[IRETH] ACK recibido. TX exitoso
[APP]   RX ← src=0x1 seq=3 len=2 cmd=0x03 data=0x05
```

---

## Documentación adicional
<<<<<<< HEAD

| Documento | Contenido |
|-----------|-----------|
| [`docs/bitacora.md`](docs/bitacora.md) | **Bitácora técnica:** problemas de hardware/software, Timer2, polaridad, AGC y análisis de logs |
| [`docs/hardware.md`](docs/hardware.md) | Conexiones físicas, pines y truco de 3 pines sin jumpers |
| [`docs/protocol.md`](docs/protocol.md) | Trama, CSMA/CA (backoff, NAV, More Fragments), parámetros, comparativa con Ethernet |
| [`docs/metricas.md`](docs/metricas.md) | **Métricas:** definición, cálculo, fuente y valor esperado de cada una; comparación con ALOHA y CSMA |
| [`docs/nodo_maestro.md`](docs/nodo_maestro.md) | **Monitor del canal y control:** la ESP32 publica por WiFi lo que observa en el canal; cada nodo se maneja desde su frontend por USB; arranque coordinado `GO` |
| [`docs/interfaz_serie.md`](docs/interfaz_serie.md) | **Interfaz para los frontends:** comandos y formato de todo lo que imprimen los nodos |
| [`docs/implementacion_nodo_maestro.md`](docs/implementacion_nodo_maestro.md) | Guía de implementación paso a paso del monitor, el `GO` y los frontends |
| [`docs/plan_pruebas.md`](docs/plan_pruebas.md) | Escenarios de prueba ordenados por prioridad, con tiempos estimados, y planilla de registro |
| [`docs/registro_flasheo.md`](docs/registro_flasheo.md) | Registro de backups y flasheos de los nodos, con procedimiento para la ESP32 |
| [`docs/arduino_ide_macos.md`](docs/arduino_ide_macos.md) | Setup macOS + 3 MCUs simultáneos |
| [`docs/red_auxiliar.md`](docs/red_auxiliar.md) | Opciones de red de medición evaluadas (reemplazado por el monitor del canal) |

Proyecto anterior (referencia): [`../2025-J1-HMI-Sobre-Infrarrojo/`](../2025-J1-HMI-Sobre-Infrarrojo/)
=======
Documentación para trabajar con agentes
| Documento                                                | Contenido                                                                                       |
|----------------------------------------------------------|-------------------------------------------------------------------------------------------------|
| [`docs/log.md`](docs/bitacora.md)                        | **Bitácora interna:** problemas de hardware/software, Timer2, polaridad, AGC y análisis de logs |
| [`docs/hardware.md`](docs/hardware.md)                   | Pinouts por plataforma (Arduino y ESP32), conexión de módulos IR                                |
| [`docs/protocol.md`](docs/protocol.md)                   | Trama, CSMA/CA, parámetros, comparativa con Ethernet                                            |
| [`docs/arduino_ide_macos.md`](docs/arduino_ide_macos.md) | Setup macOS + 3 MCUs simultáneos                                                                |
| [`docs/red_auxiliar.md`](docs/red_auxiliar.md)           | Red I2C de medición (para etapa siguiente)                                                      |
>>>>>>> catedra/main

---

## Roadmap

- [x] Diseño del protocolo IREthernet (trama + CSMA/CA)
- [x] Librería `IREthernet` (Arduino + ESP32)
- [x] Firmware 3 nodos genéricos
- [x] Documentación hardware y protocolo
- [ ] Pruebas con los 3 nodos en simultáneo
<<<<<<< HEAD
- [x] Definición de métricas (ver `docs/metricas.md`)
- [x] Registro en vivo de la ESP32 por WiFi (ver `docs/nodo_maestro.md`)
- [ ] Monitor del canal en la ESP32 y arranque coordinado `GO` (firmware listo, falta verificar en hardware)
- [ ] Frontend de control por USB y página del monitor del canal (ver `docs/interfaz_serie.md`)
- [ ] Contadores nuevos y modos de carga y testigo (ver `docs/metricas.md`, sección 8)
=======
- [ ] Red auxiliar de medición I2C (ver `docs/red_auxiliar.md`) (puede que lo solucionemos conectando los 3 nodos a una pc sola)
- [ ] Interfaz web en ESP32 para monitoreo de colisiones y métricas
>>>>>>> catedra/main
