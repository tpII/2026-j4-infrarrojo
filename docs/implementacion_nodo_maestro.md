# Implementación del nodo maestro y las métricas — Guía de tareas

Guía para implementar con Claude Code (u otra persona del grupo) lo diseñado en
[nodo_maestro.md](nodo_maestro.md) y [metricas.md](metricas.md). Está pensada para
trabajar **un paso por vez**: cada paso compila, se flashea, se prueba en hardware y se
documenta antes de pasar al siguiente.

---

## 0. Antes de empezar

**Leer primero**, en este orden:

1. [nodo_maestro.md](nodo_maestro.md): qué se construye y por qué.
2. [metricas.md](metricas.md), secciones 8 y 9: contadores y modos a agregar.
3. [protocol.md](protocol.md): trama, CSMA/CA y parámetros.
4. [bitacora.md](bitacora.md), sección 2: problemas ya resueltos, para no reintroducirlos.
5. [registro_flasheo.md](registro_flasheo.md): toolchain, puertos y procedimiento de
   flasheo de la ESP32.
6. El código: `IREthernet/IREthernet.h`, `IREthernet/IREthernet.cpp`,
   `node_A/node_A.ino`, `node_B/node_B.ino`, `node_C/node_C.ino`.

**Rama de trabajo:** crear `feature/nodo-maestro` a partir de `feature/newProtocol`.
Un commit por paso.

## 1. Entorno

| Elemento | Valor |
|----------|-------|
| `arduino-cli` | 1.5.1 (el del Arduino IDE) |
| Cores | `arduino:avr` 1.8.8, `esp32:esp32` 3.3.12 |
| Librerías | IRremote 4.7.1, IREthernet (este repo, carpeta `IREthernet/`) |
| FQBN | `arduino:avr:uno` (A y B), `esp32:esp32:d1_uno32` (C) |
| Puertos (Windows) | A = COM10, B = COM5, C = COM13 |
| Monitor multipuerto | `C:\Users\estan\irb-tools` (`mon.py`, `step.py`) |

**Flasheo de la ESP32:** el circuito de auto-programación del clon no funciona. Hay que
unir **IO0 con GND**, presionar RESET, flashear, retirar el cable y presionar RESET.
Claude Code tiene que **pedirle a la persona** que haga eso y esperar la confirmación
antes de flashear.

## 2. Restricciones que no se pueden romper

- **No modificar los tiempos de CSMA/CA** (`IRETH_*_MS`, `CW_*`, `MAX_RETRY`, etc.). Son
  el resultado de las pruebas del 2026-10-25 (bitácora 2.10 a 2.12).
- **`#include <IRremote.hpp>` solo en `IREthernet.cpp`** (bitácora 2.1).
- **Los comandos serie actuales siguen funcionando igual** (`B`, `1`, `2`, `3`, `A`,
  `M`, `C`, `T`, `S`, `R`, `?`, `X`). El monitor serie es el respaldo de la terminal web.
- **Memoria del Uno:** la versión actual ya usa el 76 % de la flash (24642 B). Antes y
  después de cada cambio en A y B, anotar el uso de flash y de RAM que informa
  `arduino-cli compile`. Si la RAM libre baja de ~300 bytes, avisar antes de seguir:
  hay riesgo de que la pila pise datos y aparezcan fallas intermitentes. Para ahorrar:
  textos con `F()`, nada de `String` nuevo en los Uno.
- **La tarea IR de la ESP32 nunca espera a la red.** Si la cola hacia la web está llena,
  se descartan líneas de registro, no se bloquea el IR.
- **Durante una corrida (fase RUN) no se emite tráfico de gestión por IR.**
- Los tres sketches comparten casi todo el código de aplicación. Mantenerlos
  sincronizados: un cambio en la capa de aplicación va en los tres.

## 3. Pasos

Cada paso indica qué hacer, en qué archivos y cómo se verifica. Un paso está terminado
cuando se cumplen **todos** sus criterios en hardware.

### Paso 1 — Registro en vivo por WiFi (solo ESP32)

**Qué:** la ESP32 levanta un punto de acceso y sirve una página con su registro en vivo.

- `node_C.ino`: WiFi en modo AP (SSID `IREthernet-C`, clave en un `#define`),
  servidor HTTP en el puerto 80 y WebSocket.
- Mover el `loop()` actual a una tarea FreeRTOS fijada en el **core 1**. WiFi y
  servidor en el **core 0**.
- Una función de log que escriba en `Serial` y en un ring buffer (~200 líneas). Una
  tarea del core 0 vacía el buffer hacia los clientes WebSocket.
- Página HTML/JS embebida en el sketch (cadena en flash): panel de registro con
  scroll automático y marca de tiempo.
- Un `#define WIFI_ENABLED 1` para poder compilar sin WiFi (lo necesita E12).

**Verificación:**
- [ ] Desde el celular, conectado a `IREthernet-C`, `http://192.168.4.1` muestra el
      registro en vivo.
- [ ] Con la página abierta, una prueba `T 1 10` desde C sigue dando PDR 10/10, como
      sin WiFi.
- [ ] Ejecutar el escenario **E12** del [plan de pruebas](plan_pruebas.md) y anotar el
      resultado en la bitácora. Si el WiFi degrada el IR, **parar acá** y revisar
      antes de seguir.

### Paso 2 — Terminal con comandos locales (solo ESP32)

**Qué:** una línea de comando en la página que ejecuta comandos en la ESP32.

- Cola de comandos web → tarea IR. La tarea IR la lee en su loop y llama a
  `processCommand()`.
- Sintaxis `@C <comando>`; sin prefijo también se toma como local.

**Verificación:**
- [ ] `@C S`, `@C M Hola`, `@C T 1 5` y `@C R` producen el mismo efecto que por serie.
- [ ] El monitor serie sigue funcionando a la vez.

### Paso 3 — Comandos remotos por IR (`APP_CMD`)

**Qué:** la terminal manda comandos a A y B por IR.

- Los tres sketches: nuevo tipo de mensaje `APP_CMD = 0x50`. El texto del comando
  viaja fragmentado con el mismo mecanismo que los strings, con `0x50` al principio del
  texto reensamblado (no se cambia el formato de fragmento).
- En A y B: al reensamblar un mensaje que empieza con `0x50` **y viene de `0x3`**,
  llamar a `processCommand()` con el resto. De otro origen: descartar y contar.
- En C: `@A …`, `@B …` envían el comando; `@* …` lo envía a A y a B y lo ejecuta local.
- La interfaz muestra si el envío tuvo ACK o falló (nodo no alcanzable).

**Verificación:**
- [ ] `@A M Hola fondo norte` y luego `@A T 2 3`: B recibe los 3 strings.
- [ ] Con A apagado, `@A S` falla tras los reintentos y la interfaz marca A como no
      alcanzable, sin colgar la ESP32.
- [ ] Un `APP_CMD` enviado desde B (prueba manual) es descartado por A.
- [ ] Anotar uso de flash y RAM de A y B.

### Paso 4 — Reportes de contadores (`APP_REPORT`) y resultados

**Qué:** la terminal trae los contadores de los tres nodos y calcula las métricas.

- A y B: comando nuevo `Q` (por serie o por gestión) que arma el reporte binario de
  32 bytes de [nodo_maestro.md, sección 6](nodo_maestro.md#6-protocolo-de-gestión-sobre-ir)
  y lo envía fragmentado a `0x3` con tipo `APP_REPORT = 0x51`.
- `@* S` en la terminal: pide `Q` a A y a B, toma los contadores locales de C y muestra
  una tabla por nodo.
- Sección de resultados: una fila por corrida con las métricas derivadas de
  [metricas.md](metricas.md) (PDR, `p_rt`, reintentos por trama, pérdida de ACK,
  goodput, latencia, equidad) y botón para exportar CSV con las columnas de la
  [planilla](plan_pruebas.md#5-planilla-de-registro).

**Verificación:**
- [ ] Tras una corrida `T 2 5` desde A, los contadores que muestra la terminal coinciden
      con los que imprime `S` por serie en A y en B.
- [ ] El CSV abre en una planilla con una fila por corrida.

### Paso 5 — Arranque coordinado (`GO`)

**Qué:** varias corridas arrancan a la vez, con referencia común de tiempo.

- Librería: usar los bits 1–2 de FLAGS como índice de copia en `sendBroadcast()`, y
  exponer el índice en `IRFrame` al recibir. Es el **único cambio en la librería** de
  todo este plan; documentarlo en `protocol.md`.
- Los tres sketches: `T` recibido por gestión queda armado sin arrancar. Un broadcast
  `GO <s>` lo arranca `s` segundos después, corrigiendo por el índice de copia. Guardar
  `millis()` del `GO` como t0.
- El maestro ejecuta `R` en los tres nodos justo antes del `GO` (para que los contadores
  cubran solo la corrida).

**Verificación:**
- [ ] Repetir la prueba de contención de la bitácora (B → A y C → A, 5 strings) lanzada
      con `GO`: 10/10 entregados, como en la prueba manual.
- [ ] En el log multipuerto, los dos emisores arrancan con menos de 50 ms de diferencia.

### Paso 6 — Contadores nuevos y modos de carga y testigo

**Qué:** lo necesario para E7b (curva de carga) y E11 (efecto captura).

- Librería: `rxBySrc[4]`, `backoffMs`; en la aplicación, histograma de latencia
  (8 cubetas de 2 s). Agregarlos al reporte (versión 2 del formato).
- Modo `L <modo> <q> <n>`: `modo` = `P` (ALOHA puro), `S` (ALOHA ranurado, ranuras de
  `T_trama` desde t0) o `C` (CSMA/CA actual). En P y S: sin carrier sense, sin ACK, sin
  reintentos, payload fijo de 8 bytes. Esto requiere un camino de envío "crudo" en la
  librería que no pase por `send()`; no modificar `send()`.
- Modo `W` (testigo): solo escucha, no transmite ni envía ACK, cuenta por origen.

**Verificación:**
- [ ] `L S 1 20` en A y B con C en `W`: todas las ranuras colisionan y C reporta cuántas
      tramas válidas recibió de cada uno.
- [ ] `L P 0.1 50` en un solo nodo da `S ≈ G` (sin colisiones posibles).
- [ ] Anotar uso de flash y RAM. Si no entra en el Uno, proponer qué recortar (por
      ejemplo, mensajes de depuración) antes de seguir.

## 4. Al terminar cada paso

1. Commit en `feature/nodo-maestro` con el número de paso en el mensaje.
2. Entrada en [bitacora.md](bitacora.md) si apareció un problema y cómo se resolvió,
   con el mismo formato de la sección 2 (problema, causa raíz, solución).
3. Fila en [registro_flasheo.md](registro_flasheo.md) con tamaño y hash de cada binario
   flasheado.
4. Si cambió algo del diseño, actualizar [nodo_maestro.md](nodo_maestro.md) para que
   siga describiendo lo que hay.

## 5. Prompt sugerido para arrancar con Claude Code

> Leé `docs/implementacion_nodo_maestro.md` y los documentos que lista en la sección 0.
> Vamos a hacer el **paso 1**. Antes de escribir código, contame qué vas a cambiar en
> `node_C.ino` y cómo vas a separar las tareas entre los dos cores. Compilá, y avisame
> cuando haya que puentear IO0 a GND para flashear la ESP32.
