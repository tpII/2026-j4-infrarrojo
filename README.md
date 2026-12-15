# IREthernet — Protocolo de Acceso al Medio IR (2026)

> Continuación del proyecto *HMI sobre Infrarrojo* (2025-J1).  
> Esta iteración implementa un protocolo de **acceso al medio compartido** (CSMA/CA)  
> sobre canal infrarrojo, al estilo Ethernet, para una red de 3 nodos.

---

## Qué es esto

El proyecto del año anterior tenía arquitectura maestro-esclavo: el ESP32 iniciaba  
siempre, los Arduinos solo respondían. No había acceso al medio compartido real.

Este año el objetivo es:

1. **3 nodos iguales** — cada uno tiene un emisor IR y un receptor IR.  
   Cualquier nodo puede iniciar una transmisión en cualquier momento.
2. **Trama propia ("IREthernet frame")** — transportada como secuencia de paquetes NEC.
3. **CSMA/CA** — Carrier Sense Multiple Access / Collision Avoidance:  
   escuchar antes de transmitir, backoff exponencial si el canal está ocupado.
4. **ACK de capa de enlace** — el receptor confirma cada frame recibido correctamente.
5. **Retransmisión automática** — hasta `MAX_RETRY=5` intentos con backoff creciente.

Además, la ESP32 (nodo C) funciona como **punto de observabilidad**: escucha todo el
canal IR y lo publica por WiFi en una página de monitoreo. El acceso al medio sigue
siendo distribuido; C no coordina a nadie. Detalle en
[`docs/nodo_maestro.md`](docs/nodo_maestro.md).

---

## Hardware

| Nodo | MCU | Dirección | Sketch |
|------|-----|-----------|--------|
| A | Arduino Uno/Nano | `0x1` | `node_A/node_A.ino` |
| B | Arduino Uno/Nano | `0x2` | `node_B/node_B.ino` |
| C | ESP32 Wemos D1 R32 | `0x3` | `node_C/node_C.ino` |

Cada nodo tiene:
- 1 módulo emisor IR de 3 pines → conectado directo a 3 pines GPIO consecutivos
- 1 módulo receptor IR de 3 pines → conectado directo a 3 pines GPIO consecutivos

Ver [`docs/hardware.md`](docs/hardware.md) para los pines exactos.

---

## Estructura

```
Taller-De-Proyecto-2/
├── README.md
├── IREthernet/                  ← librería del protocolo (Uno y ESP32)
│   ├── IREthernet.h             ← API pública
│   └── IREthernet.cpp           ← implementación CSMA/CA, ARQ, observador
├── node_A/node_A.ino            ← nodo 0x1 (Arduino)
├── node_B/node_B.ino            ← nodo 0x2 (Arduino)
├── node_C/node_C.ino            ← nodo 0x3 (ESP32): nodo + monitor del canal por WiFi
├── frontend/
│   ├── abrir_terminales.bat     ← servidor local + una pestaña por placa USB (Windows)
│   ├── terminal_nodo.html       ← terminal de control por USB (Web Serial)
│   └── panel_monitoreo_preview.html ← fuente de la página que sirve C (con modo demo)
├── docs/                        ← documentación (ver tabla abajo)
├── pruebas/                     ← logs de las sesiones de prueba en hardware
├── backups/                     ← firmware original de A y B antes del primer flasheo
├── test_led_ir/                 ← sketch de prueba del LED emisor
└── flash_nodes.sh               ← compila y flashea los nodos con arduino-cli
```

---

## Cómo usar

### 1. Entorno

- Arduino IDE o `arduino-cli`, con los cores `arduino:avr` y `esp32:esp32`.
- Librería **IRremote** (probado con 4.7.1) desde el Library Manager.
- Librería **IREthernet**: copiar o enlazar la carpeta `IREthernet/` dentro de la
  carpeta `libraries` del sketchbook de Arduino.

  ```bash
  # macOS / Linux
  ln -s "$(pwd)/IREthernet" ~/Documents/Arduino/libraries/IREthernet
  ```
  ```bat
  :: Windows (cmd, desde la raíz del repo)
  mklink /J "%USERPROFILE%\Documents\Arduino\libraries\IREthernet" "%CD%\IREthernet"
  ```
  Si OneDrive tiene la carpeta Documentos, usar la ruta del sketchbook que muestra el
  Arduino IDE en *Preferencias*.

### 2. Cargar cada sketch

| Sketch | Placa | FQBN |
|--------|-------|------|
| `node_A.ino` | Arduino Uno / Nano | `arduino:avr:uno` |
| `node_B.ino` | Arduino Uno / Nano | `arduino:avr:uno` |
| `node_C.ino` | WEMOS D1 R32 | `esp32:esp32:d1_uno32` |

Con `arduino-cli`: `PORT_A=COM5 PORT_B=COM6 PORT_C=COM7 ./flash_nodes.sh` (ver el
script). Procedimiento completo y particularidades de la ESP32 en
[`docs/registro_flasheo.md`](docs/registro_flasheo.md).

### 3. Controlar los nodos por USB

En Windows, ejecutar [`frontend/abrir_terminales.bat`](frontend/abrir_terminales.bat)
con los nodos enchufados: levanta un servidor en `http://localhost:8000` y abre en
Chrome o Edge una pestaña de [`terminal_nodo.html`](frontend/terminal_nodo.html) por
cada placa. La primera vez, cada pestaña pide elegir el puerto.

También se puede usar cualquier monitor serie a **115200 baud**. Comandos:

```
B  → broadcast a todos
1  → unicast a nodo 0x1
2  → unicast a nodo 0x2
3  → unicast a nodo 0x3
A  → ráfaga de 3 frames (genera colisiones)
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

### 4. Ver el monitor del canal

Conectarse desde el celular o la PC a la red WiFi **`IREthernet-C`** (clave
`irethernet`) y abrir **`http://192.168.4.1`**. La página muestra en vivo las tramas,
ACK, retransmisiones y errores que ve C, y las métricas derivadas (ocupación, G y S,
latencia, equidad).

Para verla sin la placa, abrir
[`frontend/panel_monitoreo_preview.html`](frontend/panel_monitoreo_preview.html) con
doble clic y usar **Reproducir demo**.

### 5. Una corrida coordinada

```
A: P 2 5      ← A arma 5 mensajes a B
B: P 1 5      ← B arma 5 mensajes a A
A: G 3        ← las dos pruebas arrancan juntas a los 3 s
C: O          ← resumen del canal visto desde C
```

---

## Documentación

| Documento | Contenido |
|-----------|-----------|
| [`docs/protocol.md`](docs/protocol.md) | Trama, CSMA/CA (backoff, NAV, More Fragments), parámetros, comparativa con Ethernet |
| [`docs/hardware.md`](docs/hardware.md) | Conexiones físicas, pines y truco de 3 pines sin jumpers |
| [`docs/nodo_maestro.md`](docs/nodo_maestro.md) | **Monitor del canal y control:** la ESP32 publica por WiFi lo que observa en el canal; cada nodo se maneja desde su frontend por USB; arranque coordinado `GO` |
| [`docs/interfaz_serie.md`](docs/interfaz_serie.md) | **Interfaz para los frontends:** comandos y formato de todo lo que imprimen los nodos |
| [`docs/metricas.md`](docs/metricas.md) | **Métricas:** definición, cálculo, fuente y valor esperado de cada una; comparación con ALOHA y CSMA |
| [`docs/plan_pruebas.md`](docs/plan_pruebas.md) | Escenarios de prueba ordenados por prioridad, con tiempos estimados, y planilla de registro |
| [`docs/bitacora.md`](docs/bitacora.md) | **Bitácora técnica:** problemas encontrados, análisis de logs y validaciones en hardware |
| [`docs/implementacion_nodo_maestro.md`](docs/implementacion_nodo_maestro.md) | Pasos de implementación del monitor, el `GO` y los frontends, con su verificación |
| [`docs/registro_flasheo.md`](docs/registro_flasheo.md) | Registro de backups y flasheos de los nodos, con procedimiento para la ESP32 |
| [`docs/arduino_ide_macos.md`](docs/arduino_ide_macos.md) | Setup en macOS con 3 MCUs simultáneos |
| [`docs/red_auxiliar.md`](docs/red_auxiliar.md) | Opciones de red de medición evaluadas (reemplazado por el monitor del canal) |

---

## Estado

- [x] Diseño del protocolo IREthernet (trama + CSMA/CA)
- [x] Librería `IREthernet` (Arduino + ESP32)
- [x] Firmware de los 3 nodos
- [x] Definición de métricas ([`docs/metricas.md`](docs/metricas.md))
- [x] Monitor del canal en la ESP32 y arranque coordinado `GO`, verificados en hardware (2026-12-04)
- [x] Terminal de control por USB y página del monitor del canal, probadas en hardware (2026-12-04)
- [ ] Verificaciones pendientes de [`docs/implementacion_nodo_maestro.md`](docs/implementacion_nodo_maestro.md) (pasos 2 a 5)
- [ ] Campaña de pruebas del plan (E1–E12, [`docs/plan_pruebas.md`](docs/plan_pruebas.md))
- [ ] Contadores nuevos y modos de carga y testigo ([`docs/metricas.md`](docs/metricas.md), sección 8)
