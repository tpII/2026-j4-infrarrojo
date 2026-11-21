# Métricas — IREthernet

Qué medimos para evaluar la comunicación y el protocolo, cómo se define cada métrica, de
dónde sale y qué valor esperamos. Este documento es la **referencia única** de métricas:
[plan_pruebas.md](plan_pruebas.md) define los escenarios y la planilla,
[nodo_maestro.md](nodo_maestro.md) define el frontend de control y el monitor del canal,
e [interfaz_serie.md](interfaz_serie.md) dice de qué líneas sale cada contador.

---

## 1. Qué preguntas responden

Las métricas se agrupan en cuatro niveles. Cada nivel responde una pregunta distinta y
permite ubicar dónde está un problema cuando algo falla.

| Nivel | Pregunta | Métricas |
|-------|----------|----------|
| **Canal óptico** (capa física) | ¿Llega la señal IR, y en qué condiciones? | Éxito por trama, PER, alcance útil, ángulo útil, tasa de tramas rotas |
| **Enlace** (trama, ARQ) | ¿Cuánto le cuesta al protocolo hacer confiable un canal que no lo es? | Reintentos por trama, pérdida de ACK, fallos de envío, integridad |
| **Acceso al medio** (MAC) | ¿Cómo se reparten el canal varios nodos que quieren transmitir? | Throughput normalizado vs. carga ofrecida, tasa de colisión, esperas, equidad, efecto captura |
| **Aplicación** (extremo a extremo) | ¿Qué ve el usuario? | PDR, goodput, latencia, mensajes descartados |

Se agrega un nivel de **sistema** (estabilidad y efecto del WiFi sobre el IR) que no
mide el protocolo sino que valida que las mediciones sean confiables.

## 2. Vocabulario

- **Paquete NEC**: unidad física, 2 bytes útiles en ~67 ms.
- **Trama**: secuencia de paquetes NEC (preámbulo, encabezado, payload, checksum). Una
  trama DATA de 8 bytes de payload dura `T_trama ≈ 1,4 s`.
- **Intento**: cada vez que una trama DATA sale al aire (`txFrames` los cuenta todos,
  incluidos reintentos y copias de broadcast).
- **Mensaje**: lo que entrega la aplicación. Puede ser 1 trama (modo contador) o varias
  (string fragmentado de hasta 96 bytes).
- **Corrida**: una ejecución de `T <d> <n>` con los contadores en cero antes de empezar.
- **Nodo testigo**: nodo que no transmite datos y solo escucha, para medir lo que ocurre
  en el canal sin participar (técnica de testigo rotativo: el rol se pasa de nodo en nodo
  entre corridas).

## 3. Métricas del canal óptico

| Métrica | Definición y cálculo | Unidad | Fuente | Esperado |
|---------|----------------------|--------|--------|----------|
| **Éxito por trama de ida** `p_ida` | Fracción de tramas que llegan completas y con checksum válido al receptor. Se mide con **broadcast** (no hay ACK que la contamine): `(rxData + rxDup) / txFrames`, con `rxData + rxDup` del receptor y `txFrames` del emisor. | % | `S` en emisor y receptor | > 95 % dentro del alcance útil |
| **Éxito por trama ida y vuelta** `p_rt` | Fracción de intentos unicast que terminan con ACK: `txOk / txFrames` en el emisor. Incluye la trama de ida **y** el ACK de vuelta. | % | `S` en el emisor | ≈ `p_ida · p_vuelta` |
| **Éxito del enlace de vuelta** `p_vuelta` | Se estima como `p_rt / p_ida`. Separa los sentidos del enlace: la ESP32 maneja el LED a 3,3 V y su emisión es más débil. | % | derivada | — |
| **PER** (Packet Error Rate) | `PER = 1 − p_ida`. Es la tasa de error por trama del canal, sin corrección del protocolo. | % | derivada | < 5 % en alcance útil |
| **Tasa de tramas rotas** | `rxErrors / (rxData + rxDup + rxErrors + rxOthers)` en el receptor: tramas que empezaron (preámbulo detectado) pero no se completaron. Sube con ruido de luz o IR ajeno. | % | `S` en el receptor | Cerca de 0 sin interferencia |
| **Alcance útil** | Mayor distancia con `p_ida ≥ 90 %`, por sentido de enlace. | cm | E1 | 50–100 cm con línea de vista |
| **Ángulo útil** | Mayor desvío respecto del eje con `p_ida ≥ 90 %`, girando solo el receptor y luego solo el emisor. Da el diagrama de directividad. | grados | E2 | — |

> **Por qué separar ida y vuelta.** En unicast el emisor solo ve `p_rt`. Un enlace puede
> funcionar bien en un sentido y mal en el otro; si solo miráramos `p_rt` no sabríamos
> cuál falla. El broadcast no tiene ACK, así que mide un solo sentido.

## 4. Métricas del enlace (confiabilidad)

| Métrica | Definición y cálculo | Unidad | Fuente | Esperado |
|---------|----------------------|--------|--------|----------|
| **Reintentos por trama** | `txRetries / txOk` en el emisor. Costo de la confiabilidad. Con canal ideal es 0; en teoría tiende a `1/p_rt − 1`. | intentos | `S` | < 0,2 en alcance útil |
| **Pérdida de ACK** | `rxDup / rxData` en el receptor unicast. Cada duplicado es una trama que llegó pero cuyo ACK se perdió y el emisor retransmitió. | % | `S` en el receptor | Cerca de `1 − p_vuelta` |
| **Tasa de fallo de envío** | `txFail / (txOk + txFail)`: tramas abandonadas tras `MAX_RETRY = 5` intentos o `MAX_DEFER = 10` esperas. | % | `S` | 0 dentro del alcance útil |
| **Integridad** | Mensajes entregados cuyo contenido difiere del enviado, o entregados dos veces. | cantidad | comparación de texto en el log | **0 siempre** |

**Validación del ARQ contra el modelo.** Con `p_rt` medido y 5 intentos, la probabilidad
de que una trama se entregue es `1 − (1 − p_rt)^5`. Para un mensaje de `k` fragmentos,
`PDR_teórico = [1 − (1 − p_rt)^5]^k`. Si el PDR medido queda muy por debajo, las pérdidas
no son independientes (ráfagas, obstrucción intermitente o colisiones repetidas) y eso
también es un resultado.

**Condición de éxito del protocolo:** el PDR puede bajar, pero la integridad tiene que
ser 100 %. Un mensaje se entrega exacto o se descarta; nunca mezclado ni duplicado.

## 5. Métricas de acceso al medio (MAC)

### 5.1 Throughput normalizado frente a la carga ofrecida

Es la métrica central para comparar el protocolo contra los modelos ALOHA y CSMA. Se
expresa en unidades de **tiempo de trama**, como en la bibliografía:

- **Carga ofrecida `G`**: intentos de transmisión (de todos los nodos) por tiempo de
  trama. `G = (Σ txFrames) · T_trama / duración`.
- **Throughput `S`**: tramas entregadas sin colisión por tiempo de trama.
  `S = (Σ txOk) · T_trama / duración` (en el modo sin ACK, `txOk` se reemplaza por las
  tramas válidas que cuenta el receptor).

`S` está entre 0 y 1: `S = 1` sería el canal ocupado el 100 % del tiempo con tramas
útiles. Para que `T_trama` sea constante, estas corridas usan payload fijo (modo
contador o tramas de 8 bytes).

**Modelos teóricos de referencia:**

| Modelo | Fórmula | Máximo |
|--------|---------|--------|
| ALOHA puro | `S = G · e^(−2G)` | 0,184 en `G = 0,5` |
| ALOHA ranurado | `S = G · e^(−G)` | 0,368 en `G = 1` |
| CSMA no persistente | `S = G · e^(−aG) / [G(1 + 2a) + e^(−aG)]` | depende de `a` |

`a = τ / T_trama` es el tiempo de detección relativo al tiempo de trama. En una red
cableada `τ` es el retardo de propagación y `a` es muy chico. En este canal la
propagación es despreciable, pero un nodo tarda **~170 ms en detectar** que otro empezó a
transmitir (pausa inicial + primer paquete NEC), así que `a ≈ 0,17 / 1,4 ≈ 0,12`. Ese
`a` relativamente grande reduce la ventaja de CSMA sobre ALOHA, y es uno de los puntos
que el experimento debe mostrar.

**Población finita.** Las fórmulas anteriores suponen infinitos nodos. Con 3 nodos,
`G` no puede crecer libremente: un nodo half-duplex no ofrece más de 1 trama por tiempo
de trama (`G_i ≤ 1`), así que `G ≤ 3`. Para ALOHA ranurado con `N` nodos que transmiten
con probabilidad `q` por ranura, `S = N · q · (1 − q)^(N−1)`. Las curvas medidas se
grafican junto a la versión infinita y la finita (`N = 3`).

**Cómo se genera la carga.** Hace falta un modo de prueba nuevo en el firmware
(ver sección 8): cada nodo emite tramas con probabilidad `q` por ranura de `T_trama`,
con tres variantes que se eligen por comando:

1. **ALOHA puro**: sin carrier sense, sin ACK, sin reintentos, instante de inicio
   aleatorio.
2. **ALOHA ranurado**: igual, pero los inicios alineados a ranuras de `T_trama`,
   contadas desde el `GO` (referencia común de tiempo, ver
   [nodo_maestro.md, sección 6](nodo_maestro.md#6-arranque-coordinado-go)).
3. **CSMA/CA**: el protocolo completo, tal como está.

Se barre `q` (por ejemplo 0,05; 0,1; 0,2; 0,33; 0,5; 0,8) para obtener entre 6 y 8
puntos de la curva `S(G)` por variante.

### 5.2 Otras métricas de acceso al medio

| Métrica | Definición y cálculo | Unidad | Fuente | Esperado |
|---------|----------------------|--------|--------|----------|
| **Tasa de colisión** (inferida) | Fracción de intentos sin ACK atribuibles a colisión: `(txRetries_contención − txRetries_base) / txFrames`, donde la base es la misma corrida con un solo emisor. El canal IR no permite detectar colisiones, así que se infieren por ausencia de ACK. | % | `S`, E7 | Baja con CSMA/CA; alta en ALOHA |
| **Esperas por trama** | `deferrals / txOk`: veces que el nodo encontró el canal ocupado o en NAV. Incluye la cesión propia del canal (1 por mensaje), así que el piso es `1 / fragmentos por mensaje`. | esperas | `S` | Crece con la contención |
| **Tiempo en backoff** | Tiempo acumulado en backoff y NAV por trama entregada. | ms | contador nuevo `backoffMs` | — |
| **Equidad** | Índice de Jain sobre las tramas entregadas por cada emisor: `J = (Σ x_i)² / (N · Σ x_i²)`. Vale 1 con reparto perfecto y `1/N` si un nodo acapara el canal. | 0–1 | `txOk` de cada emisor | > 0,95 (ningún nodo en inanición) |
| **Efecto captura** | Con dos emisores que colisionan a propósito (ver abajo), fracción de colisiones en que el testigo igual decodifica correctamente **una** de las dos tramas: `capturas / colisiones`. Muestra si el receptor "se engancha" con la señal más fuerte. | % | testigo, contador nuevo `rxBySrc[]` | Depende de la diferencia de potencia recibida |

**Medición del efecto captura.** Dos emisores en modo ALOHA ranurado con `q = 1`,
arrancados con un `GO` (transmiten en todas las ranuras), así que **todas** las tramas
colisionan. El tercer nodo es testigo y cuenta cuántas tramas válidas recibe de cada
emisor (`rxBySrc[]`). `capturas = rxBySrc[A] + rxBySrc[B]`, `colisiones = ranuras`.
Se repite variando la distancia de uno de los emisores al testigo, para relacionar la
captura con la diferencia de potencia recibida. Después se rota el rol de testigo.

## 6. Métricas de aplicación (extremo a extremo)

| Métrica | Definición y cálculo | Unidad | Fuente | Esperado |
|---------|----------------------|--------|--------|----------|
| **PDR** (Packet Delivery Ratio) | Mensajes entregados completos sobre mensajes enviados. Unicast: `ok / n` en el emisor. Broadcast: `msgsOk / n` (o `dataRx / n`) **en cada receptor**. | % | `[TEST] fin`, `S` | 100 % en alcance útil |
| **Goodput** | Bytes útiles de aplicación entregados por segundo: `ok · bytes_msg / duración`. No cuenta encabezados, ACK, reintentos ni copias. | B/s | `goodput_Bps` | ~2 B/s (string, un emisor) |
| **Eficiencia** | `goodput / tasa bruta del canal`. La tasa bruta es 2 bytes cada ~170 ms ≈ 11,8 B/s. Muestra cuánto se lleva el overhead del protocolo. | % | derivada | — |
| **Latencia media** | Tiempo por mensaje entregado: `ms / ok`. Incluye espera de canal, reintentos y la cesión del canal (`YIELD = 1 s`). | s | `[TEST] fin` | ~8 s (string de 16 B) |
| **Latencia p95 y máxima** | Percentil 95 y máximo del tiempo desde que la aplicación llama a enviar el mensaje hasta que termina (con éxito). Muestra la cola de la distribución, que el promedio esconde. | s | contador nuevo (histograma) | — |
| **Mensajes descartados** | `msgsDropped` en el receptor: mensajes a medias descartados por fragmento faltante, nuevo mensaje o timeout de 30 s. | cantidad | `S` | 0 sin obstrucción |

## 7. Métricas de sistema

| Métrica | Definición | Fuente | Esperado |
|---------|------------|--------|----------|
| **Estabilidad** | Reinicios espontáneos o cuelgues durante una corrida larga (E10). Se detectan por `uptime` en el reporte. | `uptime_ms` | 0 |
| **Efecto del WiFi sobre el IR** | Diferencia de `p_ida` y `rxErrors` en la ESP32 con el WiFi apagado y con la terminal web abierta transmitiendo logs. Valida que el monitoreo fuera de banda no perturba el canal medido. | `S` en la ESP32 | Diferencia no significativa |
| **Consumo** | Corriente en reposo y en pico, con y sin WiFi. | amperímetro | 66 mA reposo, < 400 mA pico |

## 8. Contadores: disponibles y a agregar

Contadores que ya existen en el firmware (`S` en cualquier nodo):

| Contador | Capa | Significado |
|----------|------|-------------|
| `txFrames` | enlace | Tramas DATA emitidas (incluye reintentos y copias de broadcast) |
| `txRetries` | enlace | Retransmisiones por falta de ACK |
| `txOk` / `txFail` | enlace | Llamadas a `send()` exitosas / fallidas |
| `deferrals` | MAC | Esperas por canal ocupado, NAV o cesión propia |
| `rxData` | enlace | Tramas DATA nuevas recibidas |
| `rxDup` | enlace | Duplicadas descartadas (ACK perdidos en unicast, copias en broadcast) |
| `rxErrors` | físico | Tramas que empezaron pero no se completaron |
| `rxOthers` | enlace | Tramas válidas dirigidas a otro nodo |
| `msgsOk` / `msgsDropped` | aplicación | Strings reensamblados completos / descartados |
| `dataRx` | aplicación | Mensajes de contador recibidos |

Contadores y modos que hay que **agregar** para cubrir las métricas de este documento:

| Agregado | Para qué métrica | Costo en RAM (Uno) |
|----------|------------------|--------------------|
| `rxBySrc[4]`: tramas válidas recibidas por origen | Efecto captura, equidad vista por el testigo | 8 B |
| `backoffMs` (uint32): tiempo acumulado en backoff y NAV | Tiempo en backoff | 4 B |
| Histograma de latencia por mensaje (8 cubetas de 2 s) | Latencia p95 y máxima | 16 B |
| Modo de carga `L <modo> <q> <n>` (ALOHA puro, ranurado, CSMA) | Throughput vs carga | — |
| Modo testigo `W` (solo escucha, no transmite ni envía ACK) | Efecto captura, testigo rotativo | — |

En el nodo C, el **observador del canal** ya da por enlace los DATA, retransmisiones,
ACK, ACK perdidos y la latencia DATA → ACK, además de la ocupación del canal y las
tramas rotas por motivo ([interfaz_serie.md, sección 4](interfaz_serie.md#4-observador-del-canal-solo-c)).
Cubre `rxBySrc[]` cuando C es el testigo.

## 9. Cómo se obtienen

1. **Desde el frontend de control de cada nodo** (forma principal, ver
   [nodo_maestro.md](nodo_maestro.md)): `R` en cada nodo, configuración, y la corrida con
   `T` (o `P` en cada emisor y un `G` para arrancarlas juntas). Al terminar, `S` en los
   receptores. Cada frontend calcula las métricas de su nodo y exporta su fila en CSV;
   las filas de los nodos de una corrida se juntan en la planilla.
2. **Desde el monitor del canal (C):** ocupación, colisiones (tramas rotas),
   retransmisiones y ACK perdidos vistos desde C.
3. **Por monitor serie** (respaldo): los mismos comandos, y las métricas se calculan a
   mano desde las líneas `[TEST] fin`, `[STATS]` y `[APPSTATS]`.

Cada punto de medición se repite **3 veces** y se informa media y dispersión (mínimo y
máximo, o desvío estándar). Las condiciones (distancia, ángulo, superficie, iluminación)
se registran en la planilla de [plan_pruebas.md](plan_pruebas.md#5-planilla-de-registro).

## 10. Relación métrica — escenario

| Métrica | Escenarios donde se mide |
|---------|--------------------------|
| `p_ida`, `p_rt`, PER | E1, E2, E3, E4, E5 |
| Alcance y ángulo útil | E1, E2 |
| Tasa de tramas rotas | E4, E5 |
| Reintentos, pérdida de ACK, fallos | Todos |
| Integridad | Todos |
| `S` vs `G` (ALOHA y CSMA) | E7b |
| Tasa de colisión, esperas, equidad | E6, E7 |
| Efecto captura | E11 |
| PDR, goodput, latencia | Todos |
| Estabilidad | E10 |
| Efecto del WiFi | E12 |
