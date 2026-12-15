# Monitor del canal, GO y frontends — Guía de tareas

Guía para implementar lo diseñado en [nodo_maestro.md](nodo_maestro.md) y
[metricas.md](metricas.md). Se trabaja **un paso por vez**: cada paso compila, se
flashea, se prueba en hardware y se documenta antes de pasar al siguiente.

> El plan se rehízo el 2026-11-21: los pasos de comandos y reportes por IR del plan
> anterior se eliminaron (ver [nodo_maestro.md, sección 9](nodo_maestro.md#9-historia-de-la-decisión)).

---

## 0. Antes de empezar

**Leer primero**, en este orden:

1. [nodo_maestro.md](nodo_maestro.md): qué se construye y por qué.
2. [interfaz_serie.md](interfaz_serie.md): comandos y formato de todo lo que imprimen
   los nodos (es el contrato con los frontends).
3. [protocol.md](protocol.md): trama, CSMA/CA, FLAGS y referencia de tiempo del
   broadcast.
4. [bitacora.md](bitacora.md), sección 2: problemas ya resueltos, para no reintroducirlos.
5. [registro_flasheo.md](registro_flasheo.md): toolchain, puertos y procedimiento de
   flasheo de la ESP32.
6. El código: `IREthernet/IREthernet.h`, `IREthernet/IREthernet.cpp`,
   `node_A/node_A.ino`, `node_B/node_B.ino`, `node_C/node_C.ino`.

**Rama de trabajo:** `feature/nodo-maestro`. Un commit por paso.

## 1. Entorno

| Elemento | Valor |
|----------|-------|
| `arduino-cli` | 1.5.1 (el del Arduino IDE) |
| Cores | `arduino:avr` 1.8.8, `esp32:esp32` 3.3.12 |
| Librerías | IRremote 4.7.1, WebSockets 2.7.2 (Markus Sattler, solo C), IREthernet (este repo, carpeta `IREthernet/`) |
| FQBN | `arduino:avr:uno` (A y B), `esp32:esp32:d1_uno32` (C) |
| Puertos (Windows) | A = COM10, B = COM5; C cambia según el puerto USB (COM11 o COM13). Identificar siempre por el banner |
| Monitor multipuerto | `C:\Users\estan\irb-tools` (`mon.py`, `step.py`, `build.sh`) |

**Flasheo de la ESP32:** el circuito de auto-programación del clon no funciona. Hay que
unir **IO0 con GND**; con el cable puesto, `esptool --before default-reset` entra solo en
modo descarga. Flashear a **115200 baud** (con el cable actual, a más velocidad se
corta). Después, retirar el cable y resetear. Claude Code tiene que **pedirle a la
persona** que ponga y saque el cable y esperar la confirmación.

## 2. Restricciones que no se pueden romper

- **No modificar los tiempos de CSMA/CA** (`IRETH_*_MS`, `CW_*`, `MAX_RETRY`, etc.). Son
  el resultado de las pruebas del 2026-10-25 (bitácora 2.10 a 2.12).
- **`#include <IRremote.hpp>` solo en `IREthernet.cpp`** (bitácora 2.1).
- **Los comandos serie existentes siguen funcionando igual** y el **formato de las
  líneas** de [interfaz_serie.md](interfaz_serie.md) no cambia sin actualizar ese
  documento: los frontends dependen de él.
- **Memoria del Uno:** hoy 26 172 B de flash (81 %) y 1109 B de RAM libre. Antes y
  después de cada cambio en A y B, anotar el uso que informa `arduino-cli compile`. Si
  la RAM libre baja de ~300 bytes, avisar antes de seguir. Para ahorrar: textos con
  `F()`, nada de `String` nuevo en los Uno.
- **La tarea IR de la ESP32 nunca espera a la red**, y el callback del observador solo
  encola: no imprime ni procesa adentro de la librería.
- **Ningún tráfico de control por IR**, salvo el GO antes de una corrida.
- Los tres sketches comparten casi todo el código de aplicación. Mantenerlos
  sincronizados: un cambio en la capa de aplicación va en los tres.

## 3. Pasos

### Paso 1 — Registro en vivo por WiFi (solo ESP32) — ✅ hecho

Commits `ee5baf3` y `b50bc01`. Verificado en hardware el 2026-11-04: página en el
celular, `T 1 10` igual con y sin WiFi, E12 preliminar sin efecto sobre la recepción de
C ([bitácora 2.13](bitacora.md#213-brownout-de-la-esp32-al-encender-el-wifi)).

### Paso 2 — Observador del canal (librería + C) — verificado en hardware (2026-12-04), salvo un ítem

**Qué:** C informa todo lo que escucha (ver [nodo_maestro.md, sección 5](nodo_maestro.md#5-monitor-del-canal-nodo-c)).

- Librería: `setObserver()`, eventos RX/TX/ERR/STRAY, solo en ESP32 (`IRETH_OBSERVER`).
- `node_C.ino`: cola de eventos, análisis por enlace, líneas `[OBS]`/`[CHAN]`/`[LINK]`,
  comandos `O`, `O 0`, `O 1`.

**Verificación** (resultados en [bitácora, sección 6](bitacora.md#6-validación-en-hardware-del-monitor-del-canal-y-el-go-2026-12-04)):
- [x] `T 2 5` desde A con C sin transmitir: C muestra 5 `[OBS] RX … src=1 dst=2 tipo=DATA`
      con `nota=nueva` y sus 5 ACK con `nota=ack lat_ms=…`; `O` da `[LINK] 1>2 data=5
      ack=5`.
- [x] Sin contención, los `retx` de `[LINK] 1>2` en C coinciden con `txRetries` de A. Con
      contención, C no puede atribuir a un enlace los intentos que chocaron: la cuenta es
      Σ `txRetries` de los emisores ≈ Σ `retx` + 2 × `sin_preambulo` (con dos emisores).
- [x] Contención (A ↔ B con GO): aparecen `[OBS] ERR` (`motivo=sin_preambulo`) o `retx`.
- [x] Un control remoto de TV apuntado a C produce `[OBS] SUELTO` (también con la tecla
      apretada: no se confunde con una trama rota).
- [ ] `T 1 10` desde C da el mismo resultado que en el paso 1 (el observador no afecta
      el IR). 2026-12-04: 10/10 con 1 reintento por un paquete que perdió A; repetir
      con más mensajes para descartar que sea casualidad.
- [x] Ninguna línea `[OBS] PERDIDOS` en uso normal.

### Paso 3 — Arranque coordinado (GO) — verificado en hardware (2026-12-04), faltan dos ítems

**Qué:** `P <d> <n>` arma una prueba, `G [s]` emite el GO y todas las pruebas armadas
arrancan juntas (ver [nodo_maestro.md, sección 6](nodo_maestro.md#6-arranque-coordinado-go)).

- Librería: índice de copia en los bits 1–2 de FLAGS, `IRFrame.rxMs`,
  `lastBcastRefMs` y `bcastRefMs()` (en los tres nodos).
- Los tres sketches: `APP_GO = 0x52`, comandos `P`, `G` y `X` fuera de una prueba.

**Verificación:**
- [x] **Calibrar `IRETH_BCAST_EXTRA_MS`:** en el log multipuerto, medir la separación
      entre las líneas `TX: dst=0xF … copia=1/3` y `copia=2/3` del emisor de un GO
      (`len=2`) y restarle `IRETH_BCAST_PERIOD_MS(2)` con el valor actual (1060 ms). Repetir con
      un Uno y con C como emisores. 2026-12-04, con los `t` de las `[OBS]` de C: 1062 ms
      (B) y 1059 ms (C). Queda en 0.
- [ ] Repetir la prueba de contención de la bitácora (B → A y C → A, 5 strings): `P 1 5`
      en B y en C, `G 3` en A. Resultado: 10/10 entregados, como en la prueba manual.
- [x] En el log multipuerto, los `[TEST] inicio` de los dos emisores con menos de 50 ms
      de diferencia, y `t_go_ms` ≈ 3000 en los dos. 2026-12-04: 20 ms y `t_go_ms=3000`.
- [ ] Un nodo que recibe la copia 1 o 2 (tapar su receptor durante la primera copia)
      arranca igual que los demás.
- [x] `X` desarma una prueba armada; un GO sin pruebas armadas solo imprime `[GO] …
      corrida=ninguna`.
- [x] Anotar uso de flash y RAM de A y B: 26 172 / 26 178 B (81 %), 1109 B de RAM libre
      ([registro_flasheo.md](registro_flasheo.md)).

### Paso 4 — Frontend de control (a cargo de otro integrante)

Un HTML local con Web Serial que reemplaza al monitor serie (ver [nodo_maestro.md,
sección 4](nodo_maestro.md#4-frontend-de-control-a-cargo-de-otro-integrante)). No
requiere cambios de firmware. Hecho: [terminal_nodo.html](../frontend/terminal_nodo.html) +
[abrir_terminales.bat](../frontend/abrir_terminales.bat) (sirve `frontend/` en `http://localhost`).

**Verificación:**
- [ ] Abierto con `abrir_terminales.bat` en Chrome y en Edge, se conecta a un Uno y a la
      ESP32 (esta sin reiniciarla) y reconoce qué nodo es, también después de recibir un
      string de otro nodo.
- [ ] Con la página abierta, desenchufar y volver a enchufar el nodo: reconecta solo.
- [ ] Todos los comandos de [interfaz_serie.md](interfaz_serie.md) funcionan desde la
      interfaz, igual que por el monitor serie.
- [x] Exporta un CSV con las columnas de la planilla.

  2026-12-04 (bitácora, sección 7): conexión, identidad, C sin reinicio, P/G y CSV
  probados en un navegador; faltan el otro navegador y desenchufar/enchufar.

### Paso 5 — Interfaz del monitor del canal (a cargo de otro integrante)

Página servida por C que muestra las líneas `[OBS]`, `[CHAN]` y `[LINK]` de forma
prolija (ver [interfaz_serie.md, sección 5](interfaz_serie.md#5-nodo-c-por-wifi-monitor-del-canal)).
Hecho: `INDEX_HTML` en `node_C.ino`, con la misma fuente en
[panel_monitoreo_preview.html](../frontend/panel_monitoreo_preview.html).

**Verificación:**
- [ ] Muestra en vivo tramas, ACK, retransmisiones y tramas rotas durante una prueba
      entre A y B.
- [ ] Repetir `T 1 10` desde C con la página abierta: mismo resultado que sin ella.

  2026-12-04 (bitácora, sección 7): tramas, ACK y retransmisiones en vivo coinciden con
  el `O` de C; esa corrida no tuvo colisiones (las tramas rotas se vieron en la demo).

### Paso 6 — Contadores nuevos y modos de carga y testigo — pendiente

**Qué:** lo necesario para E7b (curva de carga) y E11 (efecto captura).

- Librería: `rxBySrc[4]`, `backoffMs`; en la aplicación, histograma de latencia
  (8 cubetas de 2 s).
- Modo `L <modo> <q> <n>`: `modo` = `P` (ALOHA puro), `S` (ALOHA ranurado, ranuras de
  `T_trama` desde la referencia del GO) o `C` (CSMA/CA actual). En P y S: sin carrier
  sense, sin ACK, sin reintentos, payload fijo de 8 bytes. Requiere un camino de envío
  "crudo" en la librería que no pase por `send()`; no modificar `send()`.
- Modo `W` (testigo): solo escucha, no transmite ni envía ACK, cuenta por origen. En C,
  el observador ya cubre casi todo; hace falta en los Uno si se rota el rol de testigo.

**Verificación:**
- [ ] `L S 1 20` en A y B (armados con GO) con C sin transmitir: todas las ranuras
      colisionan y C reporta cuántas tramas válidas recibió de cada uno.
- [ ] `L P 0.1 50` en un solo nodo da `S ≈ G` (sin colisiones posibles).
- [ ] Anotar uso de flash y RAM. Quedan ~6 KB en el Uno: si no entra, proponer qué
      recortar (por ejemplo, mensajes de depuración) antes de seguir.

## 4. Al terminar cada paso

1. Commit en `feature/nodo-maestro` con el número de paso en el mensaje.
2. Entrada en [bitacora.md](bitacora.md) si apareció un problema y cómo se resolvió,
   con el mismo formato de la sección 2 (problema, causa raíz, solución).
3. Fila en [registro_flasheo.md](registro_flasheo.md) con tamaño y hash de cada binario
   flasheado.
4. Si cambió algo del diseño o del formato de las líneas, actualizar
   [nodo_maestro.md](nodo_maestro.md) e [interfaz_serie.md](interfaz_serie.md).
