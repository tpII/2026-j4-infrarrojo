# Plan de Pruebas — IREthernet

Pruebas para caracterizar el enlace y el protocolo fuera del caso ideal, y obtener datos
reales para el informe. La línea de base (triángulo a distancia muy corta, nodos
mirándose) está en la [bitácora, sección 5](bitacora.md#5-validación-en-hardware-2026-10-25).

---

## 1. Herramientas en el firmware

Todos los nodos aceptan estos comandos por el monitor serie (115200 baud):

| Comando | Qué hace |
|---------|----------|
| `R` | Pone en cero todos los contadores. Ejecutarlo **en todos los nodos** antes de cada corrida. |
| `M <texto>` / `C` | Carga un string (hasta 96 bytes) o vuelve al modo contador (1 byte por mensaje). |
| `T <d> <n>` | Envía `n` mensajes a `d` (`1`, `2`, `3` o `B` para broadcast) y al final imprime `[TEST] fin … ok= ms= goodput_Bps=` y los contadores. `X` aborta. |
| `S` | Imprime los contadores `[STATS]` (enlace) y `[APPSTATS]` (aplicación). Ejecutarlo en los **receptores** al terminar. |

Contadores disponibles:

| Contador | Significado |
|----------|-------------|
| `txFrames` | Tramas DATA emitidas (incluye reintentos y copias de broadcast) |
| `txRetries` | Retransmisiones por falta de ACK |
| `txOk` / `txFail` | Llamadas a `send()` exitosas / fallidas |
| `deferrals` | Esperas por canal ocupado, NAV o cesión propia del canal (1 por mensaje) |
| `rxData` | Tramas DATA nuevas recibidas |
| `rxDup` | Tramas duplicadas descartadas. En unicast indica **ACK perdidos**; en broadcast, copias repetidas. |
| `rxErrors` | Tramas que empezaron (preámbulo) pero no se completaron bien |
| `rxOthers` | Tramas válidas dirigidas a otro nodo |
| `msgsOk` / `msgsDropped` | Strings reensamblados completos / descartados por incompletos |
| `dataRx` | Mensajes de contador recibidos |

## 2. Métricas

La definición completa de cada métrica (fórmula, unidad, contador del que sale y valor
esperado) está en [metricas.md](metricas.md). Resumen de las que se calculan en todas
las corridas, con `n` mensajes enviados:

| Métrica | Cálculo | Qué indica |
|---------|---------|------------|
| **PDR** (tasa de entrega de mensajes) | `ok / n` en el emisor (unicast). En broadcast, `msgsOk / n` (o `dataRx / n`) **en cada receptor**. | Confiabilidad vista por la aplicación |
| **Éxito por trama de ida** `p_ida` | `(rxData + rxDup) / txFrames` en broadcast | Calidad del canal en un solo sentido (PER = 1 − `p_ida`) |
| **Éxito por trama ida y vuelta** `p_rt` | `txOk / txFrames` en unicast | Calidad del canal contando el ACK |
| **Reintentos por trama** | `txRetries / txOk` | Costo de la confiabilidad |
| **Pérdida de ACK** | `rxDup / rxData` en el receptor | Calidad del enlace de vuelta (receptor → emisor) |
| **Goodput** | `goodput_Bps` (bytes útiles / s) | Rendimiento real |
| **Latencia media** | `ms / ok` | Tiempo por mensaje entregado |
| **Integridad** | Mensajes con contenido distinto al enviado. Debe ser **0** siempre. | Que no vuelva el problema de mensajes mezclados |
| **Equidad** (contención) | Índice de Jain sobre `txOk` de cada emisor | Reparto del canal entre emisores |

En E7b se agrega el throughput normalizado `S` frente a la carga ofrecida `G`, para
contrastarlo con ALOHA y CSMA ([metricas.md, sección 5](metricas.md#5-métricas-de-acceso-al-medio-mac)).

**Condición de éxito del protocolo:** puede bajar el PDR, pero la integridad tiene que
ser 100 %. Un mensaje se entrega exacto o se descarta; nunca se entrega mezclado ni
duplicado.

## 3. Procedimiento general

1. Ubicar los nodos y **medir**:
   - distancia LED emisor → receptor, en cm
   - ángulo respecto del eje
   - altura
   - superficie y obstáculos
   - iluminación (luxómetro del celular, si es posible)
   - hora
2. `R` en los tres nodos.
3. Emisor: `C` (modo contador) o `M <texto>` y después `T <d> <n>`.
4. Al terminar, `S` en los receptores.
5. Anotar una fila en la planilla (sección 5).
6. **Repetir 3 veces** cada punto para tener la dispersión.

Valores sugeridos:
- **Modo contador:** `n = 20`. Mide el canal trama por trama (~4 s por mensaje).
- **Modo string:** `n = 5` con `M Hola fondo norte` (16 bytes, 3 fragmentos). Mide la entrega de mensajes completos.

Cuando esté el [frontend de control](nodo_maestro.md#4-frontend-de-control-a-cargo-de-otro-integrante),
los pasos 2 a 5 se hacen desde el frontend de cada nodo en lugar del monitor serie.
Para arrancar varios emisores a la vez: `P <d> <n>` en cada emisor y `G 3` en
cualquier nodo. El monitor del canal de C muestra en vivo las colisiones y
retransmisiones.

Mientras tanto, para escenarios largos conviene ejecutar desde la PC con el monitor multipuerto, que deja
todo en un único log con timestamps: `mon.py` / `step.py`, ver
[registro_flasheo.md](registro_flasheo.md).

## 4. Escenarios, por prioridad

Los escenarios están ordenados de **más a menos importante**. Se arranca por arriba;
si no alcanzan los tiempos, se recorta desde abajo. Los identificadores (E1, E2, …) se
mantienen para no romper las referencias desde otros documentos.

| Orden | Escenario | Por qué en este lugar | Depende de | Tiempo aprox. |
|-------|-----------|-----------------------|------------|---------------|
| 1 | **E1** — Alcance (distancia) | Define las distancias de todos los demás escenarios. | — | 1 h |
| 2 | **E7** — Carga y contención | Es el objetivo central: varios nodos compartiendo el canal sin inanición. | — | 1 h |
| 3 | **E4** — Obstrucción parcial y pérdidas forzadas (las mejores para probar fallos) | La mejor prueba de que el ARQ recupera pérdidas y la integridad es 100 %. | — | 40 min |
| 4 | **E12** — Efecto del WiFi sobre el IR | Valida que el monitor del canal por WiFi no altera las mediciones. Va antes de cualquier medición con C y el WiFi encendido. | E1 (mitad del alcance) | 15 min |
| 5 | **E7b** — Curva de carga (ALOHA y CSMA) | Contraste contra ALOHA y CSMA, pedido explícitamente en el plan. | `GO` y modo `L` | 1,5 h |
| 6 | **E3** — Reflexión (sin línea de vista directa) | El plan propone topología difusa por rebote en el techo: esta prueba dice si es viable. | — | 1 h |
| 7 | **E6** — Nodo oculto (hidden terminal) | Muestra el caso que CSMA/CA no resuelve. Es corta y muy explicativa. | — | 20 min |
| 8 | **E5** — Interferencia de luz e IR ajeno | Ruido real del canal y filtrado del checksum y del preámbulo. | Lámparas, control remoto | 30 min |
| 9 | **E2** — Ángulo | Ángulos útiles, mencionados en el plan. | — | 1 h |
| 10 | **E11** — Efecto captura | Efecto captura, mencionado en el plan. | `GO`, modos `L` y `W` | 45 min |
| 11 | **E9** — Robustez ante fallas de nodo | Comportamiento ante resets y nodos apagados. | — | 15 min |
| 12 | **E8** — Confiabilidad del broadcast | Ajuste fino de las copias de broadcast. | — | 20 min |
| 13 | **E10** — Estabilidad de larga duración | Estabilidad en el tiempo. Corre sola casi todo el tiempo. | — | 30 min |

Total aproximado: prioridad 1 ≈ 4,5 h, prioridad 2 ≈ 3,5 h, prioridad 3 ≈ 1 h (con 3 repeticiones por punto, sin contar el armado).

**Si el modo `L` se atrasa:** hacer E1, E7, E4 y E12, seguir con los escenarios de
prioridad 2 que no dependen de él (E3, E6, E5, E2) y volver a E7b y E11 cuando esté
listo. Ninguno depende de los frontends: con el monitor serie se pueden hacer todos.

### Prioridad 1 — Imprescindibles

Sin estas no hay informe: definen el canal, validan el protocolo y cumplen los objetivos del plan.

#### E1 — Alcance (distancia)
Par **A → B** (dos Uno, mismo hardware), alineados de frente, sobre una mesa, con el
tercer nodo apagado o tapado.
- Distancias: 10, 25, 50, 100, 150, 200, 300 cm. Seguir de a 50 cm hasta que el PDR
  sea menor al 50 %.
- Repetir los puntos clave (50, 150 cm y el último con PDR > 90 %) con **C → A** y
  **A → C**.
  - *Hipótesis a verificar:* la ESP32 maneja el LED con 3,3 V, contra 5 V del Uno. Su
    alcance de **emisión** debería ser menor. En la sesión 1, el enlace C→A ya fue el
    más débil.
- **Resultado:** curva PDR y `p` en función de la distancia, por sentido de enlace.

#### E7 — Carga y contención
Triángulo a 50 cm.
- 1 emisor (línea de base), 2 emisores simultáneos (B y C → A) y 3 emisores (A → B,
  B → C y C → A a la vez).
- Mensajes de 1, 16 y 48 bytes.
- **Resultado:** goodput total, PDR por nodo y equidad. Verificar que no haya inanición
  (ningún nodo con PDR cercano a 0).

#### E4 — Obstrucción parcial y pérdidas forzadas (las mejores para probar fallos)
Enlace A → B a 50 cm.
- **Obstrucción estática:** interponer una hoja de papel, papel calco, acrílico de color,
  una botella con agua o una tela fina.
- **Obstrucción intermitente:** pasar la mano por el haz cada 1 a 2 s, o usar un
  ventilador o un objeto que gire delante del emisor. Genera pérdidas aleatorias de
  forma repetible.
- **Corte a mitad de mensaje:** en modo string, tapar el haz durante unos 5 s justo
  después del primer fragmento.
  - **Esperado:** el emisor reintenta y, si agota los intentos, el receptor descarta el
    mensaje (`msgsDropped`) y el siguiente llega limpio.
- **Resultado:** PDR, reintentos y `msgsDropped` en función de la obstrucción.
  **Integridad = 100 %.**

#### E12 — Efecto del WiFi sobre el IR
Enlace A → C a la mitad del alcance máximo, con C (ESP32) como receptor.
- Tres condiciones: WiFi apagado, WiFi encendido sin clientes y terminal web abierta
  recibiendo el registro en vivo.
- **Resultado:** `p_ida` y `rxErrors` de C por condición. Valida que el monitoreo fuera
  de banda no perturba las mediciones.

#### E7b — Curva de carga (ALOHA y CSMA)
Requiere el modo `L` y el [`GO`](nodo_maestro.md#6-arranque-coordinado-go). Triángulo a 50 cm.
- Los tres nodos en modo ALOHA puro, ALOHA ranurado y CSMA/CA, barriendo la
  probabilidad de transmisión por ranura `q` (0,05; 0,1; 0,2; 0,33; 0,5; 0,8).
- **Resultado:** curvas `S(G)` medidas junto a las teóricas de cada modelo
  ([metricas.md, sección 5](metricas.md#5-métricas-de-acceso-al-medio-mac)). Es el
  contraste con ALOHA y CSMA que pide el plan de proyecto.

### Prioridad 2 — Importantes

Completan la caracterización que promete el plan (alcances, ángulos, rebote, captura) y muestran los límites del protocolo.

#### E3 — Reflexión (sin línea de vista directa)
Nodos uno al lado del otro, mirando hacia una superficie a 30 y 60 cm, con una barrera
opaca entre ellos para que solo haya camino por reflexión. Superficies:
- pared blanca
- espejo
- papel aluminio (liso y arrugado)
- madera
- cartón
- tela negra
- vidrio

**Resultado:** PDR por superficie. Las superficies brillantes deberían funcionar y la tela
negra no. Esto muestra qué entornos (salas, pasillos) ayudan o perjudican.

#### E6 — Nodo oculto (hidden terminal)
B en el centro. A y C a los costados, cada uno viendo a B pero **sin verse entre sí**
(barrera opaca entre A y C). A y C le mandan strings a B al mismo tiempo:
`T 2 5` en A y en C, mandados juntos.
- Es el caso que CSMA/CA **no** resuelve por carrier sense: A y C no se escuchan.
  Las colisiones van a quedar en evidencia por la caída de PDR y el aumento de reintentos.
- Para comparar, repetir sin la barrera.
- **Resultado:** cuantifica el problema del nodo oculto. Justifica, o no, implementar
  RTS/CTS a futuro.

#### E5 — Interferencia de luz e IR ajeno
Enlace A → B a la mitad del alcance máximo.
- **Luz ambiente:** oscuridad, tubo fluorescente, lámpara LED, lámpara incandescente o
  halógena (emite mucho IR), luz solar directa cerca de una ventana.
- **IR ajeno:** apretar un **control remoto de TV** apuntando a los receptores durante la
  prueba. Muchos usan NEC, el mismo protocolo físico. Es la prueba más directa de ruido
  en el canal y de que el checksum y el preámbulo filtran bien.
- **Resultado:** PDR y `rxErrors` por condición. Integridad = 100 %.

#### E2 — Ángulo
Distancia fija (la mitad del alcance máximo de E1). Girar **solo el receptor** 0°,
15°, 30°, 45°, 60° y 90°. Después repetir girando **solo el emisor**.
- **Resultado:** diagrama de directividad del receptor y del emisor. Define en qué zona
  pueden ubicarse los nodos.

#### E11 — Efecto captura
Requiere el [`GO`](nodo_maestro.md#6-arranque-coordinado-go) y los modos `L` y `W`. Dos
emisores en modo ALOHA ranurado con `q = 1` (todas sus tramas colisionan) y el tercer
nodo en modo testigo. Con C de testigo, su observador del canal ya da los conteos.
- Empezar con los dos emisores a la misma distancia del testigo y acercar uno de a
  10 cm.
- Rotar el rol de testigo entre los tres nodos.
- **Resultado:** fracción de colisiones en que el testigo decodifica una de las dos
  tramas, en función de la diferencia de distancia.

### Prioridad 3 — Complementarias

Suman robustez al informe pero se pueden recortar si no llegamos.

#### E9 — Robustez ante fallas de nodo
- Resetear el **emisor** (botón RESET) a mitad de un string. Esperado: el receptor
  descarta el mensaje por timeout (30 s) o al llegar el próximo mensaje.
- Resetear el **receptor** a mitad de un string. Esperado: el emisor reintenta y después
  falla, o completa si el receptor vuelve a tiempo. El receptor no entrega el mensaje
  a medias.
- Apagar un nodo y mandarle un unicast. Esperado: `txFail`, sin bloquear al emisor.

#### E8 — Confiabilidad del broadcast
A emite `T B 10` con string. B y C a distancias distintas: uno cerca y otro cerca del
límite de E1.
- **Resultado:** PDR por receptor, y copias recibidas (`rxData + rxDup`) sobre
  `txFrames`. Indica si 3 copias alcanzan o si conviene cambiar `IRETH_BCAST_REPEAT`
  (requiere reflashear).

#### E10 — Estabilidad de larga duración
`T 2 200` en modo contador (~15 min) y `T 1 50` desde B y C a la vez con strings.
- **Resultado:** que no haya cuelgues ni reinicios espontáneos, y que el PDR se mantenga
  estable en el tiempo.

## 5. Planilla de registro

Una fila por corrida (CSV o planilla compartida):

```
fecha,hora,escenario,emisor,receptor,modo,bytes_msg,n,distancia_cm,angulo_rx,angulo_tx,
superficie_obstaculo,iluminacion,ok,ms,goodput_Bps,txFrames,txRetries,txFail,deferrals,
rx_rxData,rx_rxDup,rx_rxErrors,rx_msgsOk,rx_msgsDropped,integridad_ok,observaciones
```

Los valores de `ok` a `deferrals` salen de las líneas `[TEST] fin` y `[STATS]` del
emisor. Los `rx_*` salen de `S` en el receptor.
