# Interfaz de los nodos para los frontends

Qué reciben y qué mandan los nodos, para construir las dos interfaces web sin tener que
leer el firmware:

- **Frontend de control** (un HTML local en cada PC): maneja **un** nodo por USB
  (Web Serial), reemplaza al monitor serie del Arduino IDE.
- **Monitor del canal** (página servida por el nodo C por WiFi): muestra lo que C
  observa en el canal IR.

Las dos leen las mismas líneas de texto. Ver el diseño en [nodo_maestro.md](nodo_maestro.md).

---

## 1. Conexión por USB (frontend de control)

El frontend es [terminal_nodo.html](../frontend/terminal_nodo.html) (Web Serial, Chrome o Edge). Se
abre con [abrir_terminales.bat](../frontend/abrir_terminales.bat): levanta un servidor local en
`http://localhost:8000` (8000–8010, el primero libre) que sirve solo la carpeta `frontend/`,
y abre una pestaña por cada placa USB que encuentra (y otra si se enchufa una nueva
mientras está abierto). Hace falta `localhost` porque Web Serial no funciona en un
archivo abierto con doble clic.

- La primera vez cada pestaña pide elegir el puerto (regla del navegador). Después cada
  pestaña abre sola el primer puerto autorizado que esté libre; si otra pestaña ya lo
  tiene, prueba el siguiente.
- El COM que pasa el lanzador (`?com=COMx`) es solo informativo: el navegador no expone
  el nombre del puerto. **Qué nodo es lo dice el nodo** (ver abajo).
- Si se desenchufa la placa, la pestaña reconecta sola cuando vuelve **esa misma** placa.
  Si la identidad cambia, limpia contadores e historial.

| Parámetro | Valor |
|-----------|-------|
| Velocidad | 115200 baud, 8N1 |
| Comandos | Una línea de texto terminada en `\n` (también acepta `\r`) |
| Salida | Líneas de texto UTF-8 terminadas en `\r\n` (hay acentos y emojis) |

**Al abrir el puerto:**

- **Arduino Uno (A y B):** abrir el puerto reinicia la placa (señal DTR) y a los ~2 s
  imprime el banner. Es normal.
- **ESP32 (C): abrir el puerto con DTR y RTS en `false`**
  (`port.setSignals({ dataTerminalReady: false, requestToSend: false })` apenas se abre).
  Si quedan activas, la placa se reinicia o, peor, queda en modo descarga y no responde.
  Como no se reinicia, para identificarla hay que mandarle `?`.

**Identificar el nodo:** cualquiera de estas líneas trae la dirección.

```
[IRETH] Iniciado. addr=0x1 sendPin=3 recvPin=8          ← al arrancar
=== IREthernet Nodo 0x1 ===                             ← al arrancar y con '?'
=== IREthernet Nodo 0x3 (ESP32) ===                     ← C, con '?'
```

Expresión sugerida, anclada al principio de la línea:
`/^\s*(?:=+\s*)?IREthernet\s+(?:—\s+)?Nodo\s+0x([123])\b/` o
`/^\[(?:IRETH\] Iniciado\.|STATS\]) addr=0x([123])\b/`. **No** buscar `Nodo 0x` en
cualquier parte: `📩 [MENSAJE REENSAMBLADO] De nodo 0x1` también lo contiene.
`0x1` = A, `0x2` = B, `0x3` = C (ESP32).

## 2. Comandos

Los mismos en los tres nodos, salvo `O` (solo C). No distinguen mayúsculas.

| Comando | Qué hace | Respuesta principal |
|---------|----------|---------------------|
| `?` | Menú | Banner `=== IREthernet Nodo 0x… ===` y líneas del menú |
| `M <texto>` | Carga un string (hasta 96 bytes) para los envíos | `[APP] Mensaje seteado: "…" (N bytes)` |
| `C` | Vuelve al modo contador (1 byte por mensaje) | `[APP] Mensaje borrado. …` |
| `B` | Un mensaje broadcast | log `[APP]` / `[IRETH]` |
| `1` / `2` / `3` | Un mensaje unicast a ese nodo | log `[APP]` / `[IRETH]` |
| `A` | Ráfaga: broadcast + unicast a los otros dos | log |
| `T <d> <n>` | Prueba: `n` mensajes a `d` (`1`, `2`, `3` o `B`) | `[TEST] inicio …` … `[TEST] fin …` + `[STATS]` + `[APPSTATS]` |
| `P <d> <n>` | Arma la prueba sin arrancarla: arranca con un GO | `[TEST] armada …` |
| `G [s]` | Emite un GO: las pruebas armadas de **todos** los nodos arrancan a los `s` segundos (3–60, por defecto 3) | `[GO] …` |
| `X` | Durante una prueba: la aborta. Si hay una armada: la desarma | `[TEST] abortado` / `[TEST] corrida armada cancelada` |
| `S` | Contadores | `[STATS]` + `[APPSTATS]` |
| `R` | Pone los contadores en cero (en C también el observador) | `[APP] Estadísticas reseteadas` |
| `O` | **Solo C:** resumen del canal | `[CHAN]`, `[CHAN-ERR]`, `[LINK]…` |
| `O 0` / `O 1` | **Solo C:** apaga / prende las líneas `[OBS]` por evento | `[APP] Líneas [OBS] …` |

**Mientras corre una prueba (`T`), el nodo solo lee `X`.** Lo demás queda en el buffer
y se procesa al terminar. Conviene deshabilitar los botones entre `[TEST] inicio` y
`[TEST] fin`.

**Cuánto tarda:** cada mensaje unicast de 1 byte tarda ~3 s con el canal limpio, y más
de 20 s si el destino no responde (5 reintentos). Un string de 16 bytes son 3 tramas.

## 3. Líneas con formato fijo

Todas empiezan con una etiqueta entre corchetes y siguen con pares `clave=valor`
separados por espacios. Los valores nunca tienen espacios. Los números de dirección y
`addr` van en hexadecimal (`0x1`, o sin prefijo en `[OBS]`/`[LINK]`); el resto en
decimal. Los tiempos `t=` y `*_ms=` son `millis()` **del nodo que imprime** (no están
sincronizados entre nodos).

### `[STATS]` — contadores del enlace (todos los nodos)

```
[STATS] addr=0x1 txFrames=14 txRetries=4 txOk=10 txFail=0 deferrals=9 rxData=0 rxDup=0 rxErrors=0 rxOthers=0
```

| Clave | Significado |
|-------|-------------|
| `txFrames` | Tramas DATA emitidas (incluye reintentos y las 3 copias de cada broadcast) |
| `txRetries` | Retransmisiones por falta de ACK |
| `txOk` / `txFail` | Envíos exitosos / fallidos |
| `deferrals` | Esperas por canal ocupado, NAV o cesión propia del canal |
| `rxData` | Tramas DATA nuevas recibidas |
| `rxDup` | Duplicadas descartadas (en unicast: ACK perdidos; en broadcast: copias) |
| `rxErrors` | Tramas que empezaron pero no se completaron bien |
| `rxOthers` | Tramas válidas dirigidas a otro nodo |

### `[APPSTATS]` — contadores de aplicación (todos los nodos)

```
[APPSTATS] msgsOk=5 msgsDropped=0 dataRx=0
```

`msgsOk`: strings reensamblados completos. `msgsDropped`: strings incompletos
descartados. `dataRx`: mensajes de contador recibidos.

### `[TEST]` — pruebas

```
[TEST] armada dst=0x2 n=5 (esperando GO)
[TEST] inicio dst=0x2 n=5 bytes/msg=16
[TEST] inicio dst=0x2 n=5 bytes/msg=16 t_go_ms=3004      ← si la arrancó un GO
[TEST] abortado
[TEST] fin dst=0x2 enviados=5 ok=5 ms=39065 goodput_Bps=2.05
[TEST] corrida armada cancelada
```

- `t_go_ms`: cuántos ms después de la referencia del GO arrancó. En todos los nodos de
  una misma corrida debería ser casi igual (el valor pedido `s × 1000`).
- `[TEST] fin` va seguida de `[STATS]` y `[APPSTATS]` del emisor: con eso se arma una
  fila de la planilla. `dst=0xF` es broadcast.

### `[GO]` — arranque coordinado

```
[GO] Emitiendo GO, inicio en 3 s
[GO] origen=0x1 copia=0 ref_ms=81234 inicio_en_ms=870 corrida=armada
[GO] origen=0x1 copia=1 ref_ms=55120 inicio_en_ms=1904 corrida=ninguna
[GO] !! No se pudo emitir (canal ocupado)
```

`copia`: qué copia del broadcast recibió ese nodo (0, 1, 2). `ref_ms`: referencia común
de tiempo, en el reloj local. `inicio_en_ms`: cuánto falta para arrancar.
`corrida=ninguna`: ese nodo no tenía nada armado (solo registra la referencia).

### Mensajes recibidos (para mostrarlos, no tienen `clave=valor`)

```
[APP] RX ← src=0x1 seq=5 len=8 HEX: 40 30 48 6F 6C 61 20 66
📩 [MENSAJE REENSAMBLADO] De nodo 0x1 (16 bytes, msg=3):
   HEX:   48 6F 6C 61 …
   ASCII: "Hola fondo norte"
   [Dato simple] Contador: 7
[APP] ⚠️ Mensaje incompleto de 0x1 descartado (timeout). Tenía 12 bytes: "…"
```

### Otras etiquetas

| Etiqueta | Contenido |
|----------|-----------|
| `[IRETH]` | Log de la capa de enlace (TX, ACK, backoff, NAV, errores). Para mostrar, no para procesar |
| `[DEBUG RX]`, `[DEBUG TX]` | Paquetes NEC crudos. Conviene ocultarlas por defecto |
| `[APP]`, `[APP-TX]` | Log de la aplicación |
| `[SYS]` | Solo C: arranque (core, WiFi deshabilitado o brownout) |
| `[WEB]` | Solo C: AP listo, dispositivos y navegadores que se conectan o desconectan |

Las líneas `[IRETH]` con `ERROR`, `!!` o `⚠️` son fallas y conviene resaltarlas.

## 4. Observador del canal (solo C)

C escucha **todo** lo que llega a su receptor, sea o no para ella, y lo informa. No
intercepta nada: los mensajes siguen su camino normal.

**Límites:** C solo ve lo que le llega (si A y B se hablan fuera de su alcance, no se
entera) y mientras transmite está sorda (sus propias tramas salen como `[OBS] TX`).

### `[OBS]` — un evento por línea

```
[OBS] RX t=120345 dur=740 src=1 dst=2 tipo=DATA seq=5 len=2 more=0 copia=0 nota=nueva
[OBS] RX t=121317 dur=573 src=2 dst=1 tipo=ACK seq=5 len=0 more=0 copia=0 nota=ack lat_ms=804
[OBS] RX t=125020 dur=740 src=1 dst=2 tipo=DATA seq=6 len=2 more=0 copia=0 nota=nueva
[OBS] RX t=129410 dur=740 src=1 dst=2 tipo=DATA seq=6 len=2 more=0 copia=0 nota=retx
[OBS] TX t=130100 dur=740 src=3 dst=F tipo=DATA seq=9 len=2 more=0 copia=0 nota=nueva
[OBS] ERR t=131200 dur=420 motivo=checksum paquetes=5 src=1 dst=2 tipo=DATA seq=7 len=4
[OBS] ERR t=133000 dur=468 motivo=hdr_timeout paquetes=0
[OBS] SUELTO t=134500 proto=19 addr=0x07 cmd=0x0C
[OBS] SUELTO t=135031 proto=0 addr=0x00 cmd=0x00
[OBS] SUELTO t=135199 proto=0 addr=0x00 cmd=0x00
[OBS] SUELTO t=135368 proto=2 addr=0x00 cmd=0x00
[OBS] ERR t=135031 dur=405 motivo=sin_preambulo paquetes=3
[OBS] PERDIDOS n=3
```

| Campo | Significado |
|-------|-------------|
| `RX` / `TX` | Trama válida escuchada / trama emitida por C |
| `t`, `dur` | Inicio estimado (comienzo del preámbulo) y duración, en ms del reloj de C |
| `src`, `dst` | Direcciones en hex sin prefijo (`F` = broadcast) |
| `tipo` | `DATA`, `ACK`, `NAK`, `BEACON` |
| `seq`, `len` | Número de secuencia y bytes de payload |
| `more` | 1 si el emisor sigue con otro fragmento del mismo mensaje |
| `copia` | Índice de copia de un broadcast (0, 1, 2) |
| `nota` | Lo que deduce C (tabla de abajo) |
| `lat_ms` | En ACK: ms entre el fin del DATA y el fin de su ACK |

| `nota` | Significado |
|--------|-------------|
| `nueva` | DATA nuevo de ese enlace (o broadcast nuevo) |
| `retx` | Retransmisión: mismo SEQ que el DATA anterior, cuyo ACK C no vio (colisión o DATA perdido) |
| `retx_ack_perdido` | Retransmisión de un DATA cuyo ACK **C sí vio**: el ACK no llegó al emisor |
| `copia_bcast` | Copia repetida de un broadcast ya visto |
| `ack` | ACK de un DATA visto |
| `ack_repetido` | Otro ACK del mismo DATA (el receptor reconfirmó una retransmisión) |
| `ack_sin_data` | ACK de un DATA que C no escuchó |

`retx` solo cuenta las retransmisiones de un DATA que C **decodificó**. Si dos nodos
transmiten a la vez, C no entiende ninguno de los dos intentos (salen como
`ERR motivo=sin_preambulo`), y el intento siguiente le parece `nueva`.

**`ERR` — trama rota:** indica **colisión** o ruido. Dos casos:

- **Empezó con un preámbulo y no se completó.** `motivo` = `hdr_timeout`,
  `len_timeout`, `len_invalido`, `payload_timeout`, `cs_timeout`, `end_invalido` o
  `checksum`. `paquetes` = cuántos paquetes NEC llegaron después del preámbulo; los
  campos `src`, `dst`, `tipo`, `seq` aparecen solo si `paquetes ≥ 1`, y `len` si
  `paquetes ≥ 2`.
- **`motivo=sin_preambulo`:** una ráfaga de 2 o más señales sueltas seguidas (menos de
  400 ms entre una y otra) distintas entre sí o indescifrables (`proto=0`). Es lo que
  deja una colisión de dos nodos que arrancan juntos, o una trama cuyo preámbulo C no
  escuchó. Las señales de la ráfaga salen antes como `SUELTO` (una por paquete) y el
  `ERR` llega ~400 ms después de la última, con `t` y `dur` de toda la ráfaga y
  `paquetes` = cuántas señales tuvo. En los contadores, la ráfaga cuenta como un error y
  sus señales dejan de contar como sueltas.

**`SUELTO` — señal IR que no es inicio de trama:** un control remoto, ruido de una
lámpara, o un paquete de una ráfaga (ver `sin_preambulo`). Un control remoto con la tecla
apretada repite siempre la misma señal: sigue contando como suelta. `proto` es el número
de protocolo de IRremote 4.7.1 (0 = desconocido, 2 = pulse distance, 7 = NEC,
9 = ONKYO, 19 = Samsung).

**`PERDIDOS`:** eventos que no entraron en la cola de C (32 eventos) porque llegaron
demasiados juntos. No debería pasar en uso normal.

### `[CHAN]`, `[CHAN-ERR]`, `[LINK]` — resumen

Se imprime con `O`, y solo cada 30 s si hubo actividad. Acumula desde el último `R`.

```
[CHAN] t=180000 ventana_ms=60000 ocupado_pct=34.2 propio_pct=4.3 rx=40 tx=3 errores=2 sueltos=1 perdidos=0
[CHAN-ERR] hdr_timeout=1 len_timeout=0 len_invalido=0 payload_timeout=0 cs_timeout=0 end_invalido=0 checksum=1 sin_preambulo=0
[LINK] 1>2 data=10 retx=3 copias=0 ack=10 ack_perdido=1 sin_ack=0 pendiente=0 bytes=10 lat_ack_ms=804
[LINK] 2>1 data=0 retx=0 copias=0 ack=0 ack_perdido=0 sin_ack=0 pendiente=0 bytes=0 lat_ack_ms=0
[LINK] 3>F data=1 retx=0 copias=2 ack=0 ack_perdido=0 sin_ack=0 pendiente=0 bytes=2 lat_ack_ms=0
```

| Campo | Significado |
|-------|-------------|
| `ocupado_pct` | % del tiempo con el canal ocupado (tramas, tramas rotas y señales sueltas) |
| `propio_pct` | Parte de lo anterior en que transmitía C (estaba sorda) |
| `rx`, `tx` | Tramas válidas escuchadas / emitidas por C |
| `errores`, `sueltos` | Tramas rotas / señales sueltas (desglose de errores en `[CHAN-ERR]`, con `sin_preambulo` al final) |
| `[LINK] s>d` | Un enlace origen→destino (`F` = broadcast) |
| `data`, `bytes` | DATA nuevos y sus bytes de payload |
| `retx`, `ack_perdido` | Retransmisiones; de ellas, cuántas fueron por un ACK que C vio pero no llegó |
| `copias` | Copias repetidas (broadcast) |
| `ack`, `lat_ack_ms` | ACK vistos y latencia media DATA→ACK |
| `sin_ack` | DATA que quedaron sin ACK visible |
| `pendiente` | 1 si el último DATA todavía no tiene ACK |

En un ACK, el enlace es el del DATA que confirma: el ACK de B a A cuenta en `1>2`.

## 5. Nodo C por WiFi (monitor del canal)

| Parámetro | Valor |
|-----------|-------|
| Red | AP `IREthernet-C`, clave `irethernet`, hasta 4 dispositivos |
| Página | `http://192.168.4.1` (puerto 80): el monitor del canal (`INDEX_HTML` en `node_C.ino`) |
| Datos | WebSocket `ws://192.168.4.1:81/`, solo lectura |

**Mensajes del WebSocket:** cada mensaje de texto es una línea del log de C, con el
formato `<ms> <línea>`, por ejemplo:

```
120345 [OBS] RX t=120345 dur=855 src=1 dst=2 tipo=DATA seq=5 len=2 more=0 copia=0 nota=nueva
```

- `<ms>`: `millis()` de C cuando empezó la línea.
- Son **las mismas líneas** que salen por el puerto serie de C, así que se procesan con
  el mismo código.
- Al conectarse, el navegador recibe primero las últimas ~200 líneas guardadas.
- Si el navegador se atrasa más de 200 líneas, llega
  `… [WEB] … N líneas perdidas (la web se atrasó)`.
- Líneas de más de 160 bytes llegan partidas en dos mensajes.
- El servidor corta a un cliente que deja de responder en ~20 s (heartbeat).

**La página.** La fuente es [panel_monitoreo_preview.html](../frontend/panel_monitoreo_preview.html)
y es idéntica al contenido de `INDEX_HTML` en `node_C/node_C.ino` (cadena
`R"HTML( … )HTML"`): un único archivo con el CSS y el JS adentro, porque la placa no
tiene sistema de archivos. Si se cambia una, copiar a la otra y reflashear C. **Ojo:** el
preprocesador de Arduino cuenta las comillas dobles aunque estén dentro de la cadena; una
comilla doble suelta en una línea (por ejemplo `/"/g`) hace que tome funciones de JS como
C++ y la compilación falla con `'function' does not name a type`. Usar `\x22`. Abierta
desde la PC (`file://`) muestra el botón **Reproducir demo**, que pasa 60 s de líneas
reales de C (sesión del 2026-12-04, dos colisiones de A y B).

- Al (re)conectarse al WebSocket empieza de cero: el servidor reenvía las últimas ~200
  líneas y se vuelven a procesar, así que no se cuentan dos veces. Si se corta, reintenta
  cada 2 s.
- Todo lo que muestra es **el canal visto desde C**: G y S salen del tiempo de aire de
  las tramas que C escucha (cada colisión cuenta como dos intentos), y `p_rt` como ACK
  vistos sobre intentos. Para el informe valen los contadores de los emisores
  (`[STATS]`, `[TEST] fin`).
- La ocupación se reancla en cada `[CHAN]` (tecla `O` o al terminar una corrida).
- Exporta un CSV con una fila por corrida guardada (botón **Guardar corrida**).

## 6. Métricas a partir de las líneas

Las fórmulas están en [metricas.md](metricas.md) y las columnas del CSV en la
[planilla del plan de pruebas](plan_pruebas.md#5-planilla-de-registro). Las básicas:

| Métrica | De dónde sale |
|---------|---------------|
| PDR (unicast) | `ok / enviados` de `[TEST] fin` del emisor |
| PDR (broadcast) | `msgsOk / n` (string) o `dataRx / n` (contador) del `[APPSTATS]` de cada receptor |
| Éxito ida y vuelta `p_rt` | `txOk / txFrames` del emisor |
| Reintentos por trama | `txRetries / txOk` del emisor |
| Pérdida de ACK | `rxDup / rxData` del receptor, o `ack_perdido` del `[LINK]` de C |
| Goodput | `goodput_Bps` de `[TEST] fin` |
| Latencia media | `ms / ok` de `[TEST] fin` |
| Equidad (varios emisores) | Índice de Jain sobre `txOk` de cada emisor |
| Ocupación del canal | `ocupado_pct` de `[CHAN]` |
