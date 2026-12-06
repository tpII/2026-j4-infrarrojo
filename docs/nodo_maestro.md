# Monitor del canal (ESP32) y control de los nodos

> [!NOTE]
> Rediseño del 2026-11-21. Reemplaza al "nodo maestro" que manejaba los tres nodos desde
> una sola terminal enviando comandos y reportes por IR. El nombre del archivo se mantiene
> para no romper los enlaces. El historial de la decisión está en la sección 9.

---

## 1. Objetivo

Cada nodo funciona conectado a **un dispositivo distinto** y se maneja desde ese
dispositivo. Ninguno depende de los otros para ser configurado. Sobre eso se agregan dos
herramientas independientes:

1. **Frontend de control** (uno por nodo): reemplaza al monitor serie del Arduino IDE.
2. **Monitor del canal** (en el nodo C): muestra lo que pasa en la comunicación, sin
   intervenir.

Además, para los escenarios que necesitan que varios nodos arranquen a la vez, cualquier
nodo puede emitir un **GO**, una única trama broadcast.

## 2. Principio: observar, no gestionar

| Plano | Qué viaja | Quién decide | Cambia con este diseño |
|-------|-----------|--------------|------------------------|
| **Datos** | Mensajes entre nodos | Cada nodo, por CSMA/CA distribuido | **No.** Sigue siendo peer-to-peer. |
| **Control** | Comandos y contadores | Cada nodo, desde su propio frontend por USB | No viaja por IR. |
| **Observación** | Lo que pasa por el canal | El nodo C, que escucha | Sale por WiFi, **fuera de banda**. |

El canal IR solo lleva tráfico de datos (más un GO opcional antes de una corrida). No
hay comandos ni reportes por IR que ensucien lo que se quiere medir, y no hay ningún
coordinador: la ESP32 escucha y muestra, no arbitra.

## 3. Arquitectura

```
  PC 1 (Chrome/Edge)      PC 2 (Chrome/Edge)      PC 3 / celular (navegador)
  frontend de control     frontend de control     monitor del canal
        │ USB (Web Serial)      │ USB                    │ WiFi (WebSocket)
        ▼                       ▼                        ▼
   Nodo A (0x1)            Nodo B (0x2)       ┌──────────────────────────┐
   Arduino Uno             Arduino Uno        │ ESP32 — Nodo C (0x3)     │
        ▲                       ▲             │ Core 1: IREthernet +     │
        │                       │             │         observador       │
        └──────── canal IR ─────┴─────────────│ Core 0: WiFi y servidor  │
                 (datos y GO)                 └──────────────────────────┘
```

C también se puede manejar por USB con el mismo frontend de control que A y B.

## 4. Frontend de control (a cargo de otro integrante)

- **Un solo archivo HTML** autocontenido (CSS y JS adentro):
  [terminal_nodo.html](../frontend/terminal_nodo.html), en Chrome o Edge. Se abre con
  [abrir_terminales.bat](../frontend/abrir_terminales.bat), que lo sirve en `http://localhost` (sin
  instalar nada, sin Internet) y abre una pestaña por placa.
- Se conecta al nodo por USB con **Web Serial**. La primera vez el navegador pide
  elegir el puerto (regla de seguridad del navegador); después reconecta solo al
  enchufar un nodo ya autorizado.
- Reconoce qué nodo es por el banner (`=== IREthernet Nodo 0x1 ===`, `[IRETH] Iniciado.
  addr=0x1`) y se adapta.
- Ofrece todos los comandos del monitor serie (botones y formularios, más una caja de
  comando libre), muestra el log, los contadores y exporta CSV.
- **No requiere cambios en el firmware:** interpreta lo que los nodos ya imprimen.

**Por qué no puede servirlo el propio nodo:** para la PC, un Arduino Uno por USB es solo
un puerto serie; no puede presentarse como servidor web ni como pendrive (lo decide el
chip USB de la placa, no el firmware). Además quedan ~6 KB de flash libres. La ESP32 sí
podría servirlo por WiFi, pero Web Serial no funciona en páginas `http://` remotas
(exige HTTPS o `localhost`).

**Resuelto:** Web Serial no anda en un archivo abierto con doble clic (`file://`); por eso
el lanzador lo sirve desde `http://localhost`, que el navegador trata como seguro.

Formato de los comandos y de todo lo que imprimen los nodos:
[interfaz_serie.md](interfaz_serie.md).

## 5. Monitor del canal (nodo C)

### Qué informa

C escucha todo lo que llega a su receptor, sea o no para ella, y lo publica por WiFi:

- cada trama: origen, destino, tipo (DATA o ACK), SEQ, largo, bit MORE, copia de
  broadcast, inicio y duración;
- **retransmisiones** (mismo origen, destino y SEQ otra vez), distinguiendo si C había
  visto el ACK (entonces el ACK no llegó al emisor);
- ACK asociados a su DATA, con la latencia DATA → ACK; ACK huérfanos;
- **tramas rotas** (preámbulo sin trama completa, o ráfaga de paquetes sin preámbulo)
  con el motivo: indican colisiones o ruido;
- **señales sueltas** que no son inicio de trama: controles remotos, lámparas, restos;
- sus propias tramas (mientras transmite está sorda);
- un resumen periódico: ocupación del canal, errores por motivo y contadores por enlace.

Formato exacto: [interfaz_serie.md, sección 4](interfaz_serie.md#4-observador-del-canal-solo-c).

### Límites

- **Solo ve lo que le llega.** Si A y B se comunican fuera de su alcance (nodo oculto,
  E6), C no se entera. Muestra "el canal visto desde C".
- **Mientras transmite está sorda**, como cualquier nodo half-duplex. Para observar sin
  huecos, C no debe participar de la corrida.
- **No ve el estado interno de A y B** (backoff, esperas, por qué abortaron): eso lo
  muestra el frontend de control de cada uno.

### Implementación

| Aspecto | Decisión |
|---------|----------|
| Librería | `setObserver(fn)`: la librería llama a `fn` con cada evento (trama recibida de cualquier destino, trama propia, trama rota con motivo, señal suelta), con marcas de tiempo. Solo existe en ESP32 (`IRETH_OBSERVER`): en los Uno no ocupa memoria. |
| Sketch de C | El callback solo encola (32 eventos). El análisis (clasificar retransmisiones, asociar ACK, contadores por enlace) y la impresión se hacen desde el `loop()` y entre mensajes de una prueba, para no demorar la recepción ni los ACK. |
| Salida | Líneas `[OBS]`, `[CHAN]`, `[CHAN-ERR]` y `[LINK]` por serie y por WebSocket. `O` imprime el resumen, `O 0` / `O 1` apaga o prende las líneas por evento, `R` reinicia la ventana. |
| Multitarea | FreeRTOS. **Core 1**: tarea IREthernet (el `loop()` de Arduino). **Core 0**: tarea `web` con WiFi y servidor (el WiFi y lwIP del core ESP32 también están fijados al core 0). |
| Registro | En el sketch, `#define Serial Log`: `Log` escribe en el UART **y** arma las líneas de un ring buffer (200 líneas de hasta 160 bytes, protegido con `portMUX`). La librería imprime a través de `IREthernetLogOut` (solo ESP32). La tarea IR nunca espera a la red: si la web se atrasa, se pisan las líneas más viejas. |
| Servidor | `WebServer` (puerto 80) + `WebSocketsServer` (arduinoWebSockets 2.7.2, puerto 81), heartbeat de 15 s. HTML embebido en flash (sin sistema de archivos). |
| Página | Hoy sirve un visor de log simple. La interfaz del monitor (a cargo de otro integrante) lo reemplaza. |

### WiFi

| Parámetro | Valor |
|-----------|-------|
| Modo | **Punto de acceso (AP)**: no depende de la red de la facultad |
| SSID / clave | `IREthernet-C` / `irethernet` (en el sketch) |
| Dirección | `http://192.168.4.1` (página), `ws://192.168.4.1:81/` (datos) |
| Clientes | Hasta 4 dispositivos a la vez |
| Potencia de TX | 8,5 dBm (`WIFI_TX_POWER`): menos consumo y menos RF cerca del receptor IR |
| Arranque tras brownout | Sin WiFi (el nodo IR funciona igual); RESET reintenta. Ver [bitácora 2.13](bitacora.md#213-brownout-de-la-esp32-al-encender-el-wifi) |

## 6. Arranque coordinado (GO)

Algunos escenarios necesitan que varios nodos empiecen a transmitir a la vez: E7
(contención), E7b (ALOHA ranurado, que además necesita un reloj común) y E11.

1. En cada nodo, desde su frontend: `M`/`C` y **`P <d> <n>`**, que **arma** la prueba
   sin arrancarla (`[TEST] armada …`).
2. En cualquier nodo: **`G [s]`**. Emite una trama broadcast `APP_GO` (`0x52`, con `s`
   en el segundo byte) y todos los nodos con una prueba armada, incluido el que lo
   emitió, la arrancan `s` segundos después de la referencia común (3 ≤ `s` ≤ 60).
3. Cada nodo imprime `[GO] … ref_ms=…` al recibirlo y `[TEST] inicio … t_go_ms=…` al
   arrancar.

**Referencia común de tiempo:** el fin de la primera copia del broadcast. Un nodo que se
perdió las primeras copias la calcula con el índice de copia que viaja en FLAGS
([protocol.md](protocol.md#referencia-de-tiempo-del-broadcast)). Es el único cambio de
protocolo de este diseño.

**`s` mínimo de 3 s:** las tres copias del GO tardan ~2,1 s después de la primera. Con
menos, los nodos arrancarían mientras el emisor todavía está mandando copias.

**El GO es la única trama que no es de datos**, y va antes de la medición. Los
contadores no lo incluyen: cada prueba los pone en cero al arrancar.

## 7. Colisiones ("dos nodos que quieren el canal a la vez")

No hace falta un mecanismo nuevo: el CSMA/CA las evita (carrier sense, NAV, backoff
aleatorio), las detecta (vence el timeout de ACK) y las resuelve (reintentos con backoff
exponencial y un límite de intentos, así ningún nodo queda trabado). Explicación
completa en [protocol.md](protocol.md#qué-pasa-si-dos-nodos-quieren-transmitir-a-la-vez).
El monitor del canal las hace **visibles**: tramas rotas y retransmisiones en vivo.

## 8. Riesgos

| Riesgo | Mitigación |
|--------|------------|
| El WiFi altera la recepción IR de C | IR en el core 1, WiFi en el core 0. E12 preliminar (2026-11-04): sin efecto sobre la recepción de C. Falta el E12 válido a mitad del alcance, midiendo también C → A. |
| La impresión del observador demora la recepción en C | El callback solo encola; se imprime fuera de la librería. Si la cola se llena, se descartan eventos y se informa `[OBS] PERDIDOS`. |
| Referencia del GO corrida si una copia esperó por canal ocupado | Emitir el GO con el canal en silencio (antes de la corrida, que es cuando se usa). |
| Los relojes de los Uno se separan (resonador cerámico, hasta ±0,5 %) | Alcanza para arrancar juntos. En corridas largas con ranuras de tiempo, repetir el GO. |
| Web Serial no funciona con el archivo local | Publicar el frontend en GitHub Pages (HTTPS). |

## 9. Historia de la decisión

El diseño anterior (2026-10) centralizaba la gestión en C: comandos (`APP_CMD`) y
reportes de contadores (`APP_REPORT`) viajaban por IR entre C y los Uno, y una sola
terminal web manejaba los tres nodos. Se abandonó el 2026-11-21 porque:

- el tráfico de gestión ocupaba el mismo canal que se quiere medir y obligaba a separar
  fases de configuración y medición;
- el proyecto tiene que funcionar con cada nodo conectado a un dispositivo distinto;
- agregaba código a los Uno, que ya usaban el 76 % de la flash.

Se conservó el registro en vivo por WiFi de C (paso 1 del plan anterior, verificado en
hardware) y el GO, reducido a una trama.

Antes de esto, la red de medición cableada de [red_auxiliar.md](red_auxiliar.md) también
se había descartado.

## 10. Plan

Ver [implementacion_nodo_maestro.md](implementacion_nodo_maestro.md).
