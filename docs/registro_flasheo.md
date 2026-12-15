# Registro de flasheo de nodos

Registro de cada operación de backup y flasheo hecha sobre los nodos físicos, para poder
reproducirla o revertirla.

## Firmware de partida (antes de los cambios)

Los tres nodos tenían cargado el firmware del commit `f4df7e8` ("proteccion duplicados,
pinout nodo 3"). Se identificó cada placa leyendo el banner que imprime al arrancar:

| Nodo | Dirección | Placa | Puerto (PC Windows) | N.º de serie USB |
|------|-----------|-------|---------------------|------------------|
| A | `0x1` | Arduino Uno (VID `2341` / PID `0043`) | COM10 | `5533034373135130A022` |
| B | `0x2` | Arduino Uno (VID `2341` / PID `0043`) | COM5  | `557363135373515111E1` |
| C | `0x3` | ESP32 Wemos D1 R32 (USB-serie CH340, VID `1A86` / PID `7523`) | COM13 | — |

Para volver a ese firmware: `git checkout f4df7e8 -- IREthernet node_A node_B node_C`,
compilar y flashear.

## 2026-10-15 — Backup de los Arduino Uno (A y B)

- Herramienta: `avrdude` 8.0.0-arduino1 (incluido en el Arduino IDE), por bootloader
  (`-c arduino -b 115200`).
- Se leyó la flash completa (32 KiB, incluido el bootloader Optiboot) dos veces por placa.
  Las dos lecturas coincidieron:
  - Nodo A: `sha256 6915c096ada9b6d964e47c1e2e6e0aced15405f003666c9f586d865d5869b286`
  - Nodo B: `sha256 6c347d8c855b3075bf5227e75a79536ca14733105c771616042d6c0ecc176af2`
- La EEPROM **no puede leerse por bootloader**: Optiboot devuelve el contenido de la
  flash en su lugar. Flashear por bootloader no modifica la EEPROM, así que no corre riesgo.
- ⚠️ **Los archivos de este backup se perdieron.** Se habían guardado en una carpeta
  temporal (`%TEMP%`) que se limpió el 2026-10-22. El backup se repitió el 2026-10-25
  (ver más abajo), esta vez dentro del repo.

## 2026-10-15 — Intento de backup de la ESP32 (C): fallido

`esptool` 5.3.1 no pudo poner la placa en modo descarga
(`Wrong boot mode detected (0x13)`). Se probó la secuencia de reset por defecto y otra
con tiempos más largos. El reset por RTS (EN) funciona, pero el circuito de
auto-programación no baja GPIO0. Es un problema conocido en clones de la D1 R32.

**Procedimiento manual para entrar en modo descarga:** unir **IO0 con GND** con un cable y
presionar **RESET**. Después de flashear, retirar el cable y presionar **RESET** de nuevo.

## 2026-10-25 — Flasheo de la ESP32 (C) con el firmware nuevo

- **Sin backup binario previo**, por decisión del equipo: el firmware anterior se puede
  recuperar desde el código fuente en git (`f4df7e8`).
- Código: working tree sin commitear, basado en `f4df7e8` e incluye los cambios de
  fragmentación con ID/índice, reensamblado por origen, SEQ por destino, broadcast
  repetido y cola de RX durante TX.
- Toolchain: `arduino-cli` 1.5.1 (del Arduino IDE), core `esp32:esp32` 3.3.12,
  IRremote 4.7.1, FQBN `esp32:esp32:d1_uno32`.
- Binario de la aplicación: 309254 bytes,
  `sha256 c76eb1ed40454ee8c159509aa08d5f5c5191f2a53b6529d1efe8ff4c83eba5ec`.
- Escritura en COM13 a 921600 baud, con IO0 puenteado a GND. Se escribió y verificó
  (`Hash of data verified`) cada segmento:

  | Dirección | Contenido |
  |-----------|-----------|
  | `0x1000`  | bootloader |
  | `0x8000`  | tabla de particiones |
  | `0xE000`  | `boot_app0.bin` |
  | `0x10000` | aplicación `node_C.ino.bin` |

- Verificación de arranque (después de retirar el cable IO0–GND y presionar RESET): la placa
  arranca normal (`boot:0x13 SPI_FAST_FLASH_BOOT`) y muestra el banner
  `IREthernet — Nodo 0x3 (ESP32)` / `[IRETH] Iniciado. addr=0x3 sendPin=17 recvPin=16`.
- Verificación de versión: el banner es igual al del firmware anterior, así que se
  comprobó con un comportamiento que solo tiene la versión nueva. Se enviaron por serie
  `M HOLA` y `B`:

  ```text
  [APP-TX] Iniciando envío de string (4 bytes, msg=0) a dst=0xF
  [APP-TX] Fragmento 0 (4 bytes) [END]: "HOLA"
  [IRETH] TX: dst=0xF seq=13 len=6 copia=1/3
  [IRETH] TX: dst=0xF seq=13 len=6 copia=2/3
  [IRETH] TX: dst=0xF seq=13 len=6 copia=3/3
  [IRETH] Broadcast enviado (3/3 copias)
  ```

  El ID de mensaje (`msg=`), el header de 2 bytes (`len=6` para 4 caracteres) y las 3
  copias del broadcast confirman la versión nueva.
- Herramientas auxiliares (pyserial en un venv) en `C:\Users\estan\irb-tools`, fuera de
  `%TEMP%`.

## 2026-10-25 — Backup de los Arduino Uno (A y B), repetido

- Se identificó cada placa por su banner: COM10 = nodo A (0x1) y COM5 = nodo B (0x2).
  Los números de serie USB coinciden con los del 2026-10-15.
- Se leyó la flash completa dos veces por placa con el mismo procedimiento. Las dos
  lecturas coincidieron entre sí **y con los hashes del 2026-10-15**, así que las placas
  no habían cambiado.
- Archivos en [`backups/2026-10-25/`](../backups/2026-10-25/MANIFEST.md), junto con el
  comando para restaurarlos.

## 2026-10-25 — Iteraciones de firmware durante las pruebas

Las pruebas en hardware mostraron problemas del protocolo (ver la bitácora, secciones
2.8 a 2.12). Se flashearon varias versiones intermedias, siempre a los tres nodos.
Todas compiladas con el mismo toolchain:

- `arduino-cli` 1.5.1, core `arduino:avr` 1.8.8 / `esp32:esp32` 3.3.12
- IRremote 4.7.1
- FQBN `arduino:avr:uno` (A y B) y `esp32:esp32:d1_uno32` (C)

| # | Cambio principal | Log de la prueba |
|---|------------------|------------------|
| 1 | Fragmentos con ID/índice, reensamblado por origen, SEQ por destino, broadcast ×3, cola RX | `sesion1_pre_fix_backoff.log` |
| 2 | Backoff aleatorio tras fallo, slot 200 ms, texto de broadcast | `sesion2_fix_backoff.log` |
| 3 | Timeout por paquete 400 ms, NAV | `sesion3_fix_nav.log` |
| 4 | NAV 1400 ms, backoff tras diferir, esperas fuera de los reintentos, comandos `T`/`S`/`R` | `sesion4_starvation.log` |
| 5 | Bit More Fragments, NAV según el flag, cesión del canal al terminar un mensaje | `sesion6_fix_morefrag.log` |

Los logs están en [`pruebas/2026-10-25/`](../pruebas/2026-10-25/).

### Versión final cargada (iteración 5)

| Nodo | Puerto | Tamaño | sha256 del binario |
|------|--------|--------|--------------------|
| A | COM10 | 24642 B (76 %) | `6e660d2048ddbef2f9f2e65ecd3b05de4779d54a1e67e64304dbd7fc5975cfdf` (`.hex`) |
| B | COM5  | 24648 B (76 %) | `66e362668fe6af8a2fde061bac77ff49b41b4d69a85433602cda4eb920259b1c` (`.hex`) |
| C | COM13 | 312954 B (23 %) | `30bf65cf9d47d754ad5c1d355cd7facd6527cd513b4b365af3b543832d65cbc5` (`.bin`) |

En las Uno, avrdude verificó la flash después de cada escritura (`bytes of flash
verified`). En la ESP32, esptool verificó el hash de cada segmento.

### Procedimiento para la ESP32 (lecciones aprendidas)

1. Unir IO0 con GND y presionar RESET. Si `esptool` responde `Wrong boot mode detected
   (0x13)`, el cable no hace contacto: revisarlo y repetir.
2. Flashear.
3. **Retirar el cable primero y después** presionar RESET.
4. **Antes de abrir el monitor, resetear la placa por RTS y verificar el banner.** Dos
   veces la placa quedó en modo descarga después de flashear, sin responder. En una de
   ellas se perdió una corrida completa de pruebas (`sesion5_C_en_modo_descarga.log`).

## 2026-11-03 — Nodo maestro, paso 1 (registro en vivo por WiFi)

Rama `feature/nodo-maestro`. Mismo toolchain que antes, más la librería **WebSockets 2.7.2**
(Links2004/arduinoWebSockets), instalada solo en `irb-tools\sb\libraries`.

| Nodo | Puerto | Tamaño | sha256 del binario | Flasheado |
|------|--------|--------|--------------------|-----------|
| A | COM10 | 24642 B (76 %), RAM libre 1142 B | `6e660d20…5975cfdf` (`.hex`) | No: idéntico a la iteración 5 |
| B | COM5  | 24648 B (76 %), RAM libre 1142 B | `66e36266…20259b1c` (`.hex`) | No: idéntico a la iteración 5 |
| C | COM11 | 984274 B (75 %), RAM estática 83456 B | `a8c424ae7df6fe50456781f7401986293df8941cea57e02334747926c13f6894` (`.bin`) | Sí |

- El cambio en `IREthernet.cpp` (desvío del log para la terminal web) está dentro de
  `#if defined(ESP32)`: los `.hex` de A y B se recompilaron y dieron el mismo hash.
- C cambió de COM13 a COM11 al pasar su cable a otro puerto USB.
- Problema de alimentación al encender el WiFi: ver [bitácora 2.13](bitacora.md#213-brownout-de-la-esp32-al-encender-el-wifi).

### Lecciones del flasheo de este día

- Con el cable IO0–GND puesto **y haciendo buen contacto**, `esptool --before default-reset`
  entra solo en modo descarga (el reset por RTS funciona; lo que falla es bajar IO0). No hace
  falta apretar RESET. Si responde `boot:0x13`, el cable no hace contacto.
- Dos intentos con `--before no-reset` (la placa ya en modo descarga por RESET manual)
  escribieron bootloader y particiones pero se cortaron al empezar con la aplicación
  (`No more data to read from the serial port`). Con `--before default-reset` y el cable
  puesto, la aplicación se escribió y verificó a 460800 baud en 15 s.
- Si solo cambia la aplicación, alcanza con escribir `0x10000 node_C.ino.bin`.
- `irb-tools\build.sh <A|B|C>` copia las fuentes del repo a `irb-tools\src` y compila.

## 2026-11-04 — Nodo maestro, paso 1: cable nuevo, E12 preliminar y heartbeat

Solo la ESP32, de nuevo en **COM13** (cable micro-USB nuevo). A y B sin cambios.

| # | Firmware de C | Tamaño | sha256 del `.bin` |
|---|---------------|--------|-------------------|
| 1 | `WIFI_ENABLED 0` (condición "WiFi apagado" de E12) | 314038 B (23 %) | `a861b6cc0de9c4859cfdd8435e457781b4b14fb50e6f94226d0cbc1454991740` |
| 2 | Normal, con heartbeat del WebSocket y eventos del AP (**cargado**) | 985546 B (75 %), RAM estática 83456 B | `009d5917946377315a644ddac4f2c25f38ee715b9db610e392a7c5c08e02245d` |

- Con el cable nuevo, a 460800 baud el flasheo se cortó (`No more data to read from the serial
  port`) antes de escribir. A **115200 baud** funcionó las dos veces (16 s y 58 s). Usar 115200
  con este cable.

## 2026-11-05 — C vuelve al firmware de `main` para una demo

Para mostrar la versión sin WiFi, se compiló `node_C` desde `main` (protocolo de la
iteración 5, sin nada del nodo maestro) y se flasheó en **COM11** a 115200 baud.
Arranque verificado: banner sin líneas `[SYS]` ni `[WEB]`, sin brownout.

| Nodo | Tamaño | sha256 del `.bin` |
|------|--------|-------------------|
| C | 312954 B (23 %) | `bfbb6f5be4d64472ed35ac34b5e9fd519188525ec82b5756fb9f48f331871643` |

Mismo tamaño que la iteración 5 del 2026-10-25. El hash difiere porque la ESP32 guarda
en el binario la fecha y hora de compilación. A y B no se tocaron.

**Estado actual de las placas:** C tiene el firmware de `main`. Para seguir en
`feature/nodo-maestro` hay que flashear los tres nodos con la versión de esa rama
(el GO cambia la librería, así que A y B también).

## 2026-12-04 — Monitor del canal y GO (pasos 2 y 3)

Commit `0cb6572` de `feature/nodo-maestro`, los tres nodos. Mismo toolchain que el
2026-11-03 (con WebSockets 2.7.2 para C). Puertos identificados por número de serie USB
y banner.

| Nodo | Puerto | Tamaño | sha256 del binario |
|------|--------|--------|--------------------|
| A | COM10 | 26172 B (81 %), RAM libre 1109 B | `b49b5e4d52caf4836a2f215dec8d76a7ef348690338fe5c5dd4629582cd6939c` (`.hex`) |
| B | COM5  | 26178 B (81 %), RAM libre 1109 B | `b94d8841739e9c002d0f299bcdd885ab891ccc7e45f8ed180678ceb89f9bf6c3` (`.hex`) |
| C | COM13 | 990886 B (75 %), RAM estática 84960 B | `2612d587552157572f2d51b6ec3abf8a2808e3bfb7537657671bc54fd4a2c54d` (`.bin`) |

- A y B: `arduino-cli upload --verify`; avrdude informó `bytes of flash verified`.
- C: `esptool` 5.3.1 a 115200 baud, `--before default-reset` con IO0–GND puesto, los
  cuatro segmentos (`0x1000`, `0x8000`, `0xE000`, `0x10000`), porque la placa tenía el
  firmware de `main`. `Hash of data verified` en todos. Se retiró el cable, se reseteó
  por RTS y se verificó el arranque (`boot:0x13`, banner, AP listo) antes de abrir el
  monitor.
- Resultados de las pruebas: [bitácora, sección 6](bitacora.md#6-validación-en-hardware-del-monitor-del-canal-y-el-go-2026-12-04).

### Arreglos del observador (mismo día, commit `138c8f8`)

Solo C: agrupación de ráfagas (`sin_preambulo`), inicio de `[OBS] TX` después de la pausa
inicial y `webLog()` sin cortar líneas (ver [bitácora 2.14](bitacora.md#214-el-observador-no-reconoce-las-colisiones-sincronizadas)).
El cambio de la librería está dentro de `#ifdef IRETH_OBSERVER`: recompilados, los `.hex`
de A y B dieron el **mismo hash** de arriba y no se reflashearon.

| Nodo | Puerto | Tamaño | sha256 del `.bin` |
|------|--------|--------|-------------------|
| C | COM13 | 991502 B (75 %), RAM estática 84984 B | `dcca6203b1cd3cbbc5e3e715f8e39eabd372313b1fee01e8573380180b7f7b91` |

Solo la aplicación (`0x10000`), 115200 baud, IO0–GND, `Hash of data verified` (58 s).
Arranque verificado por RTS antes del monitor.

**Estado actual de las placas:** los tres nodos tienen el firmware del commit `138c8f8`.
A y B no se reflashearon porque su binario es idéntico al de `0cb6572`; C se flasheó
con el binario de esta tabla, compilado desde el mismo código que quedó en `138c8f8`.

### Página nueva del monitor (mismo día, rama `mejoras-back-front`, sin commit)

Solo C: `INDEX_HTML` reemplazado por el monitor nuevo (misma fuente que
`frontend/panel_monitoreo_preview.html`). Se grabó dos veces; la segunda, con los arreglos
de p_rt, éxito por enlace, S y el reloj de la ocupación encontrados en la primera prueba.

| Nodo | Puerto | Tamaño | sha256 del `.bin` |
|------|--------|--------|-------------------|
| C | COM13 | 1035902 B (79 %), RAM estática 84984 B | `285d3ab07a80ed7b532d6c45fdbd08ec1cbe9df6e454d6f792a825413bcaaed1` |

Solo la aplicación (`0x10000`), 115200 baud, IO0–GND, `Hash of data verified`. Arranque
verificado por RTS (`boot:0x13`, banner, AP listo). A y B no cambiaron.

### Herramientas auxiliares

- En `C:\Users\estan\irb-tools`, fuera de `%TEMP%`: venv con pyserial, copia de
  IRremote 4.7.1 y directorios de build.
- La ruta del repo tiene caracteres no ASCII y es larga, y avr-gcc no la maneja. Por eso
  las fuentes se copian a `irb-tools/src` antes de compilar.
- `mon.py`: monitor de los tres puertos que registra todo en un único log con
  timestamps y recibe comandos desde un archivo.
- `step.py`: envía comandos y espera un patrón en el log.
