# Nodo Maestro (ESP32) — Terminal centralizada por WiFi

> [!NOTE]
> Diseño para la próxima etapa: **todavía no está implementado**. Reemplaza a la red
> auxiliar cableada de [red_auxiliar.md](red_auxiliar.md) como mecanismo de monitoreo.

---

## 1. Objetivo

Manejar los tres nodos desde **una sola terminal**, servida por la ESP32 (nodo C, `0x3`)
por WiFi y accesible desde cualquier navegador (PC o celular). Desde esa terminal se
puede:

- ver el estado de los tres nodos (vivo o no alcanzable, modo, contadores);
- enviar a cualquier nodo los mismos comandos que hoy se escriben en cada monitor serie
  (`R`, `M`, `C`, `T`, `S`, …);
- lanzar corridas de prueba coordinadas (varios emisores arrancando a la vez);
- recolectar los contadores de los tres nodos y calcular las
  [métricas](metricas.md) en un solo lugar.

Hoy cada prueba requiere tres monitores serie y tres cables USB, y los arranques
"simultáneos" se hacen a mano.

## 2. Plano de gestión, no plano de datos

El nodo maestro **centraliza la gestión y la observación**, no el acceso al medio:

| Plano | Qué viaja | Quién decide | Cambia con el nodo maestro |
|-------|-----------|--------------|----------------------------|
| **Datos** | Mensajes entre nodos | Cada nodo, por CSMA/CA distribuido | **No.** Sigue siendo peer-to-peer. |
| **Gestión** | Comandos, configuración, contadores | El nodo maestro | Sí: se centraliza en la ESP32. |

Esto conserva el objetivo central del proyecto: pasar de la arquitectura maestro-esclavo
del año anterior a un medio compartido sin coordinador. La ESP32 es "maestra" de la
terminal, no del canal: no asigna turnos ni arbitra transmisiones.

## 3. Arquitectura

```
   PC / celular (navegador)
            │
            │  WiFi (HTTP + WebSocket)      ← fuera de banda, no toca el canal IR
            ▼
   ┌─────────────────────────┐
   │  ESP32 — Nodo C (0x3)   │
   │  Core 0: WiFi, servidor │
   │  Core 1: IREthernet     │
   └────────────┬────────────┘
                │  IR (comandos y reportes de gestión, en banda)
       ┌────────┴─────────┐
       ▼                  ▼
  Nodo A (0x1)       Nodo B (0x2)
  Arduino Uno        Arduino Uno
```

Los Uno no tienen WiFi, así que el tramo ESP32 → Uno usa el **mismo canal IR**, con
mensajes de gestión de la capa de aplicación (sección 6). No hace falta hardware nuevo.

El tráfico de gestión ocupa el canal que se quiere medir, así que se restringe a fases
fuera de la medición (sección 7).

## 4. WiFi

| Parámetro | Valor |
|-----------|-------|
| Modo por defecto | **Punto de acceso (AP)**: no depende de la red de la facultad |
| SSID | `IREthernet-C` (clave WPA2 configurable en el sketch) |
| Dirección | `http://192.168.4.1` |
| Modo alternativo | Estación (STA) en la red del laboratorio, con mDNS `irethernet.local` |
| Clientes | Hasta 4 navegadores a la vez (todos ven el mismo estado) |
| Potencia de TX | 8,5 dBm (`WIFI_TX_POWER`): menos consumo y menos RF cerca del receptor IR |
| Arranque tras brownout | Sin WiFi (el nodo IR funciona igual); RESET reintenta. Ver [bitácora 2.13](bitacora.md#213-brownout-de-la-esp32-al-encender-el-wifi) |

## 5. Interfaz web

Una página servida desde la memoria flash de la ESP32, con cuatro secciones:

1. **Estado de los nodos**: una tarjeta por nodo con dirección, último contacto, modo
   (normal, testigo, carga) y contadores del último reporte. Un nodo que no responde
   tras `MAX_RETRY` se marca **no alcanzable**, lo que en sí es información del canal.
2. **Terminal**: una línea de comando con selector de destino (A, B, C, Todos). Los
   comandos son los mismos del monitor serie, precedidos por el nodo:

   | Ejemplo | Efecto |
   |---------|--------|
   | `@C S` | Contadores de la ESP32 (local, inmediato) |
   | `@A M Hola fondo norte` | Carga un string en el nodo A |
   | `@A T 2 5` | El nodo A le manda 5 mensajes a B |
   | `@* R` | Contadores en cero en los tres nodos |
   | `@* S` | Trae los contadores de los tres nodos |
   | `GO 3` | Arranque coordinado de las corridas configuradas, en 3 s |

3. **Registro**: la salida de la ESP32 en tiempo real por WebSocket (las mismas líneas
   `[IRETH]`, `[APP]`, `[TEST]` que hoy se ven por serie), con marca de tiempo.
4. **Resultados**: tabla con una fila por corrida y las métricas derivadas ya calculadas
   ([metricas.md](metricas.md)), exportable a CSV con las columnas de la
   [planilla](plan_pruebas.md#5-planilla-de-registro).

## 6. Protocolo de gestión sobre IR

Se agregan dos tipos de mensaje a la **capa de aplicación** (el primer byte del payload,
como `APP_PING` o `APP_FRAG_*`). La librería `IREthernet` no cambia: los mensajes de
gestión son DATA unicast con ACK y reintentos como cualquier otro.

| Tipo | Valor | Dirección | Contenido |
|------|-------|-----------|-----------|
| `APP_CMD` | `0x50` | Maestro → nodo | Comando de texto, igual al del monitor serie (`T 2 5`). Si no entra en una trama (6 bytes de texto), se fragmenta como los strings. |
| `APP_REPORT` | `0x51` | Nodo → maestro | Contadores en binario (tabla de abajo), fragmentado. |

**Seguridad básica:** los nodos solo ejecutan `APP_CMD` cuyo origen sea `0x3`. Un
comando de otro origen se descarta y se cuenta.

**Ejecución en el nodo remoto:** al reensamblar un `APP_CMD`, el nodo llama a la misma
`processCommand()` que usa el monitor serie, así que el comportamiento es idéntico venga
el comando de la terminal o del USB. Lo que el nodo imprime por serie no viaja por IR
(sería demasiado lento); el maestro recibe solo el `APP_REPORT`.

**Formato de `APP_REPORT` (32 bytes):**

| Bytes | Campo |
|-------|-------|
| 0 | Versión del formato |
| 1 | Dirección del nodo |
| 2–5 | `uptime_ms` |
| 6–23 | `Stats`: `txFrames`, `txRetries`, `txOk`, `txFail`, `deferrals`, `rxData`, `rxDup`, `rxErrors`, `rxOthers` (9 × uint16) |
| 24–27 | `msgsOk`, `msgsDropped` (2 × uint16) |
| 28–29 | `dataRx` |
| 30–31 | `ok` de la última corrida `T` |

La duración de la última corrida y los contadores nuevos de
[metricas.md, sección 8](metricas.md#8-contadores-disponibles-y-a-agregar) se agregan en
una versión 2 del formato.

**Costo en el canal** (con ~1,4 s por trama más cesión del canal):

| Operación | Tramas | Tiempo aproximado |
|-----------|--------|-------------------|
| Comando corto (`R`, `S`, `T 2 5`) | 1 | 2–3 s |
| Comando con string (`M` de 16 B) | 4 | 6–8 s |
| Reporte de un nodo (32 B) | 6 | 9–11 s |
| `@* S` (reporte de A y B) | 12 + 2 comandos | 25–30 s |

Es lento pero aceptable, porque la gestión ocurre fuera de la medición.

## 7. Fases de una corrida

```
 CONFIG ──► GO ──► RUN ──► COLLECT
```

1. **CONFIG**: el maestro manda a cada nodo su configuración (`R`, `M`, el modo y la
   corrida pendiente `T <d> <n>`, que queda armada sin arrancar).
2. **GO**: el maestro emite un broadcast `GO <segundos>`. Todos los nodos arrancan su
   corrida a la vez, a los `<segundos>` de recibirlo. El `GO` es además la **referencia
   común de tiempo**: cada nodo guarda su `millis()` al recibirlo y todas las marcas de
   tiempo de la corrida se expresan relativas a ese instante. Es lo que necesitan el
   modo ALOHA ranurado y el arranque simultáneo de E6 y E7.
3. **RUN**: **el maestro no emite tráfico de gestión.** Puede participar como un nodo
   más o quedar como testigo (solo escucha). La terminal web sigue mostrando el
   registro local de la ESP32 por WiFi, que no toca el canal IR.
4. **COLLECT**: el maestro pide `APP_REPORT` a cada nodo, lo suma a su propio reporte y
   calcula las métricas.

**Precisión de la referencia de tiempo.** El broadcast se emite 3 veces; un nodo que se
pierde la primera copia arrancaría ~1,4 s tarde. Para corregirlo se usan los bits 1–2 del
campo FLAGS (hoy reservados) como índice de copia: el receptor resta `índice × duración
de la copia` al instante de recepción. Es el único cambio necesario en la librería. La
precisión resultante queda en el orden de algunos milisegundos (lo que tarda
`IRremote` en entregar el paquete decodificado), suficiente frente a ranuras de 200 ms o
más.

## 8. Implementación en la ESP32

| Aspecto | Decisión |
|---------|----------|
| Multitarea | FreeRTOS. **Core 1**: tarea IREthernet (el `loop()` de Arduino, que ya corre en una tarea fijada al core 1: recepción, `send()` bloqueante, comandos). **Core 0**: tarea `web` con WiFi y servidor (el WiFi y lwIP del core ESP32 también están fijados al core 0). |
| Comunicación entre tareas | Dos colas: comandos (web → IR) y líneas de registro (IR → web, ring buffer de 200 líneas de hasta 160 bytes, protegido con `portMUX`). La tarea IR nunca espera a la red: si la web se atrasa, se pisan las líneas más viejas y la página avisa cuántas se perdieron. |
| Servidor | `WebServer` (puerto 80) + `WebSocketsServer` (arduinoWebSockets 2.7.2, puerto 81). HTML y JS embebidos en flash (sin SPIFFS para simplificar el flasheo). |
| Registro | En el sketch, `#define Serial Log`: `Log` es un `Stream` que escribe en el UART **y** arma las líneas del ring buffer, así no hay que tocar cada línea de log. La librería imprime a través de `IREthernetLogOut` (solo en ESP32, por defecto `&Serial`), que el sketch apunta a `Log`; en los Uno el binario no cambia. |
| Nodo local | Los comandos `@C` se ejecutan con la misma `processCommand()`, sin pasar por IR. |

## 9. Cambios en los nodos Arduino

- En `handleFragment()`/`handleFrame()`: si el mensaje es `APP_CMD` y viene de `0x3`,
  ejecutar `processCommand()` con el texto.
- Nuevo `sendReport()` que arma los 32 bytes y los envía fragmentados a `0x3`.
- Corrida pendiente: `T` recibido por gestión queda armado y arranca con el `GO`.
- Comprobar en `runTest()` si llegó un `APP_CMD` de aborto entre mensajes (hoy solo
  se puede abortar por serie con `X`).
- RAM estimada: ~60 bytes extra (buffer del reporte y estado de la corrida). El Uno
  tiene 2 KB; conviene medir el uso actual con el reporte de compilación antes de
  agregarlo.

## 10. Riesgos

| Riesgo | Mitigación |
|--------|------------|
| Las interrupciones del WiFi alteran la decodificación IR en la ESP32 | IR fijado en el core 1, WiFi en el core 0. Se mide con el escenario E12 (mismo enlace con WiFi apagado y encendido). Si hay diferencia, se apaga el envío de registro por WebSocket durante RUN. |
| Un nodo fuera del alcance IR no se puede gestionar | Se marca no alcanzable en la interfaz; el monitor serie sigue disponible como respaldo. |
| La gestión es lenta (~10 s por reporte) | Se restringe a CONFIG y COLLECT; durante RUN no hay gestión. |
| El tráfico de gestión sesga los contadores | `R` se ejecuta al final de CONFIG, justo antes del `GO`, y el reporte se arma antes de enviarse. Así los contadores cubren solo la fase RUN. |

## 11. Alternativa cableada

Si E12 mostrara que el WiFi degrada el IR en la ESP32, o si se necesitara el log
completo de los Uno en tiempo real, se puede reemplazar el tramo IR de gestión por
**UART** entre cada Uno y la ESP32 (UART1 y UART2), con divisor resistivo de 5 V a
3,3 V en la línea TX del Uno. Funciona solo con los Uno alimentados desde la fuente
Step-Down (sin USB conectado, para liberar D0 y D1). La terminal web no cambia: solo
cambia el transporte de los comandos y los reportes.

## 12. Plan de implementación

1. Redirigir el log de la ESP32 a un ring buffer y servir una página con el registro
   en vivo por WebSocket (sin cambios en los Uno).
2. Terminal con comandos locales (`@C …`).
3. `APP_CMD` en los Uno y comandos remotos (`@A …`, `@B …`, `@* …`).
4. `APP_REPORT` y tabla de resultados con métricas y exportación CSV.
5. `GO` coordinado con índice de copia en FLAGS.
6. Modos de carga y testigo ([metricas.md, sección 8](metricas.md#8-contadores-disponibles-y-a-agregar)).
7. Escenario E12 para validar que el WiFi no perturba el IR.
