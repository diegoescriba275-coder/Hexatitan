# Agente que imagina con HexaTitan: experimento serio

Idea de **Didac** (2026-12-21), experimento de Muse. Nada publicado.
Código: `experimento.py` (reproducible, semilla 20261221), datos en
`escenas.json`, `campos.npz`, `resultados.json`, figura `trayectorias.png`.

## Diseño (qué cambió frente a la primera prueba)

- **40 escenas** aleatorias con semilla: 1-3 obstáculos (círculo o
  rectángulo girado), Re log-uniforme 50-300, inicio x=-0,85 y objetivo
  x=+0,85 con y variadas, paso geométrico verificado con A*.
- **El mundo real es el solver** propio 2D (rejilla 96, t_end=10,
  mismo esquema que el dataset 0.12; 6,6 s por escena, campos guardados).
  El planificador HexaTitan solo consulta `fluido_velocidad` de la 0.12
  real (tras `fluido_paso`, que es quien calcula la rejilla; sin ese paso
  la consulta devuelve cero, comprobado). El error de modelo se mide de
  verdad: RMSE vectorial HexaTitan vs solver en rejilla 32 fuera de
  sólidos: media **0,203**, mediana 0,184, máximo 0,693. Por nº de
  obstáculos: 1 → 0,099; 2 → 0,255; 3 → 0,362 (la mezcla multi-obstáculo
  interpola, no modela la interacción, como ya se vio en la 0.12).
- Dinámica: velocidad propia |a| ≤ 0,9 más arrastre 0,6·viento(solver),
  dt=0,05, máximo 300 pasos, radio de agente 0,03, objetivo a 0,08.
- **Ruido**: posición observada σ=0,01 y 0,03, actuación σ=0,05; los
  agentes deciden con la posición ruidosa, la colisión se evalúa con la
  real y **SDF exacta** de círculo y rectángulo girado. 2 repeticiones
  por escena con ruido común entre agentes (80 episodios por celda).
- Agentes: reactivo directo; reactivo con repulsión SDF; A* sobre
  rejilla 64 con SDF exacta sin viento; MPC-HexaTitan (32 acciones:
  16 direcciones × 2 velocidades, rollouts consultando el campo,
  coste = distancia mínima al objetivo + terminal + penalización SDF
  + energía); MPC-solver (mismo MPC con el campo real, cota superior).

## Resultados

σ=0,01 (mediana de pasos/energía solo en éxitos; ms/decisión en VM
compartida, orientativos):

| agente | éxito | colisión | timeout | pasos | energía | dmin med | ms/dec |
|---|---:|---:|---:|---:|---:|---:|---:|
| reactivo | 0,65 | 0,35 | 0 | 23 | 0,90 | 0,098 | 0,006 |
| repulsión SDF | 0,68 | 0,33 | 0 | 23 | 0,89 | 0,121 | 0,099 |
| A* sin viento | 0,96 | 0,04 | 0 | 25 | 0,96 | 0,099 | 0,017 |
| MPC-Hexa H=8 | **0,97** | **0,00** | 2 | 29 | **0,80** | 0,112* | 1,38 |
| MPC-Hexa H=12 | 0,88 | 0,00 | 10 | 37 | 0,80 | 0,112 | 2,07 |
| MPC-Hexa H=20 | 0,64 | 0,00 | 29 | 54 | 0,71 | — | 3,39 |
| MPC-solver H=12 | 0,97 | 0,00 | 2 | 39 | 0,83 | 0,092 | 1,68 |

σ=0,03: reactivo 0,62/0,38; repulsión 0,66/0,34; A* 0,91/0,05;
MPC-Hexa H=12 **0,97/0,00**; MPC-solver 0,97/0,03. Dispersión: MPC-Hexa
H=8 acierta las 2 repeticiones en 39/40 escenas; A* en 38/40 (σ=0,01) y
35/40 (σ=0,03). Pasos en éxitos p25-p75: A* 23-28, MPC-Hexa H=8 27-33.

\* dmin de H=8 no impresa en la corrida; la de H=12 es 0,112.

## Veredicto honesto

- **Planificar con el campo sí da ventaja, pero acotada.** Frente a
  reactivo y repulsión SDF la mejora es grande (éxito 0,65-0,68 → 0,97,
  colisiones 0,33-0,35 → 0). La repulsión es débil aquí porque el
  arrastre del viento empuja al agente contra los obstáculos y la
  repulsión local no lo anticipa; no es un muñeco de paja, es el fallo
  típico de lo reactivo con viento.
- **Frente a A* sin viento, la ventaja es seguridad y energía, no
  éxito ni velocidad.** A* ya logra 0,96/0,91 de éxito sabiendo solo la
  geometría; MPC-Hexa H=8 empata en éxito (0,97), elimina las
  colisiones (0,00 frente a 0,04-0,05) y gasta un 17 % menos de energía
  que A* (0,80 frente a 0,96), a cambio de más pasos (29 frente a 25)
  y ~80× más coste por decisión en Python/ctypes (1,38 ms frente a
  0,017 ms; en C con consulta por lotes bajaría, no medido).
- **El error de modelo no impide planificar bien a horizonte corto:**
  MPC-Hexa H=8 iguala a MPC-solver H=12 en éxito pese a un error de
  campo medio de 0,20. Pero el horizonte importa más que el campo:
  H=20 colapsa a 0,64 por timeouts (rollouts de acción constante
  demasiado largos, el agente se vuelve cauteloso y rodea de más).
  H=12 es inestable entre niveles de ruido (0,88 con σ=0,01 por
  timeouts, 0,97 con σ=0,03): el coste, no el campo, es el punto débil.
- Coste del solver como mundo/planificador: generar el campo cuesta
  6,6 s por escena; consultar el campo ya generado es barato. La
  ventaja de HexaTitan no es consultar, es **tener campo sin pagar el
  solver** cuando la escena cambia.

## Límites

Campo estacionario y 2D; un solo agente sin inercia propia más allá del
arrastre; acciones discretas de rumbo constante en el rollout (sin
secuencias optimizadas ni MPPI/CEM); coste MPC ajustado a mano, no
barrido; A* con mapa perfecto y sin replanificación por viento; solver
propio rejilla 96 sin estudio de convergencia en estas escenas (la
referencia 128 tenía error propio 0,010-0,024 frente a 256 en la 0.12);
tiempos en VM compartida; 40 escenas × 2 repeticiones, intervalos de
éxito anchos (±~0,04). Siguiente paso si se sigue: MPC con secuencias
(MPPI) y coste barrido, consulta por lotes en C, y escenas con
obstáculos móviles donde A* sin viento debería degradar más.

## Lectura externa traida por Didac (2026-12-21) y revision de Muse

Correcto: trayectorias MPC-Hexa cercanas a MPC-solver; reactivo/repulsion
chocan por arrastre; A* mas corto pero con colisiones y +17% energia;
ventaja estructural de tener el campo sin pagar 6,6 s de solver.
Matices: la paridad en exito 0,97/0,00 es MPC-Hexa H=8 frente a
MPC-solver H=12 (las trayectorias dibujadas son H=12); el campo es
estacionario, no hay rafagas, las colisiones de A* vienen del arrastre
constante mas ruido; recalcular A* es barato (0,017 ms), la ventaja no
es el mapa sino disponer de fisica sin solver; el coste 0,15-0,20 ms
del bucle en C es estimacion sin medir. Ajustes propuestos: coste por
paso para evitar cautela excesiva a horizonte largo y bucle rollout en
C con consulta por lotes. Pendientes de medir.

## Continuacion 2026-12-21: hibrido, dinamicas y mejoras

Codigo: `experimento2.py` (hibrido + dinamicas), `experimento3.py`
(mejoras), `experimento4.py` (MPPI dinamico y variantes),
`experimento5.py` (campo actualizado cada K pasos), `ai_planner.c`
(bucle rollout en C). Datos: `resultados2..5.json`,
`escenas_dinamicas.json`, `campos_dinamicos.npz`. Figuras:
`trayectorias_hibrido.png`, `trayectorias_dinamicas.png`.

### Frente 1: hibrido A*+MPC en las 40 escenas estaticas

A* traza la ruta, MPC-Hexa H=8 sigue un waypoint a 0,35 de arco,
penalizacion por paso lam barrida 0,01/0,05/0,20. Sigma=0,01
(sigma=0,03 entre parentesis):

| agente | exito | colision | pasos | energia | ms/dec |
|---|---:|---:|---:|---:|---:|
| A* solo | 0,96 (0,91) | 0,04 (0,05) | 25 (27) | 0,96 (1,06) | 0,016 |
| MPC-Hexa H=8 | 0,97 (1,00) | 0,00 (0,00) | 29 (29) | 0,80 (0,80) | 1,36 |
| MPC-solver H=8 | 1,00 (0,97) | 0,00 (0,03) | 29 (29) | 0,80 (0,80) | 1,11 |
| Hibrido lam=0,05 | 0,97 (0,97) | 0,00 (0,03) | 38 (38) | **0,39 (0,39)** | 1,43 |

**Hipotesis refutada en pasos, superada en energia.** El hibrido no
acerca los pasos a 25 (38), pero parte la energia por la mitad
(0,39 frente a 0,80 del MPC y 0,96 de A*): el waypoint deja que el
arrastre del viento haga el trabajo y el agente gasta poca velocidad
propia. La penalizacion por paso apenas mueve nada (lam 0,01-0,20:
pasos 38/38/37). Es un modo economico, no un modo rapido.

### Frente 2: escenas dinamicas (20 escenas nuevas)

Obstaculos moviles senoidales (amplitud 0,15-0,30, omega 0,8-1,6,
velocidad maxima ~0,48) y Re(t) variable. Mundo real: solver rejilla
64 con mascara movil precalculado por escena (pared movil aproximada
con u=0 dentro del solido, sin velocidad de pared en el borde).
Planificador HexaTitan con Galileo actualizado cada paso; rollout con
obstaculos extrapolados linealmente y campo congelado en el paso.
Sigma=0,01 (0,03 entre parentesis), 40 episodios por celda:

| agente | exito | colision | pasos | energia | ms/dec |
|---|---:|---:|---:|---:|---:|
| repulsion | 0,70 (0,70) | 0,30 (0,30) | 22 | 0,84 | 0,10 |
| A* mapa inicial | 0,72 (0,70) | 0,28 (0,30) | 23 | 0,88 | 0,017 |
| A* recalculado | 0,85 (0,80) | 0,15 (0,20) | 23 | 0,88 | 1,13 |
| **MPC-Hexa** | **1,00 (1,00)** | **0,00 (0,00)** | 29 | 0,81 | 3,14 |
| Hibrido | 0,97 (0,93) | 0,03 (0,07) | 38 | 0,44 | 3,07 |

**Hipotesis confirmada con fuerza.** Cuando el mapa deja de ser
perfecto, A* con mapa inicial colapsa a nivel reactivo (0,72/0,28) y
ni recalculandolo cada paso pasa de 0,85/0,15, porque sigue sin
viento. Imaginar con HexaTitan mantiene 1,00/0,00 en ambos ruidos.
El coste dinamico sube a ~3,1 ms/decision desde Python porque cada
paso actualiza el campo (obstaculos_ex + fluido_paso rejilla 64).

### Mejoras probadas con permiso amplio (estaticas, sigma=0,01/0,03)

| variante | exito | colision | pasos | energia | dmin | ms/dec |
|---|---:|---:|---:|---:|---:|---:|
| **MPPI K=64 H=8** | **0,99 (1,00)** | 0,01 (0,00) | **27 (28)** | **0,59 (0,60)** | **0,162** | 2,37 |
| MPPI K=128 | 1,00 | 0,00 | 27 | 0,59 | 0,164 | 4,22 |
| MPPI H=12 | 1,00 | 0,00 | 29 | 0,58 | 0,167 | 3,54 |
| Horizonte adaptativo 6/12 | 1,00 (0,99) | 0,00 (0,01) | 28 (28) | 0,77 (0,79) | 0,104 | 1,80 |
| Coste incertidumbre (gradiente) | 0,97 (1,00) | 0,00 (0,00) | 29 (29) | 0,80 (0,80) | 0,112 | 3,34 |
| Hibrido coste de tiempo 0,1/0,3 | 0,96/0,95 | 0,01/0,03 | 38 | 0,42 | 0,096 | 1,49 |
| Hibrido solo vel. maxima | 0,84 (0,96) | 0,00 | 34 | 1,33 | 0,092 | 1,02 |
| Hibrido avance 0,15 | 0,93 (0,90) | 0,00 | 62 | 0,56 | 0,087 | 1,48 |

- **MPPI es la mejora clara**: secuencias optimizadas con warm start
  baten al MPC de accion constante en todo a la vez (exito, pasos,
  energia y distancia minima 0,162 frente a 0,116), a cambio de
  2,37 ms/decision en Python. K=128 y H=12 llegan a 1,00/0,00.
- **MPPI dinamico**: 1,00/0,00 con sigma=0,01 y 0,97/0,03 con 0,03,
  pasos 27-28, energia 0,58-0,60, ~4,0-4,4 ms/decision en Python.
- Horizonte adaptativo tambien funciona (1,00/0,00, pasos 28) mas
  barato que MPPI. Incertidumbre por gradiente: neutra en metricas y
  2,4x mas cara; no compensa asi formulada.
- Negativos del hibrido: coste de tiempo no recupera pasos, solo
  velocidad maxima dispara timeouts y energia, avance corto colapsa
  a 62 pasos. El hibrido queda como modo economico (energia 0,39).

### Bucle rollout en C (ai_planner.c, libhexatitan real)

Decision MPC H=8 con 32 acciones y 256 consultas: **0,0185 ms en C**
frente a 1,38 ms desde Python/ctypes (~75x), en VM compartida.
Actualizar el campo con obstaculos moviles (obstaculos_ex +
fluido_paso rejilla 64) cuesta **4,88 ms**: en dinamico el cuello no
es decidir, es recalcular el campo cada paso. Actualizar el campo
cada 5 o 10 pasos (SDF del rollout siempre actual) mantiene
1,00/0,00 con sigma=0,01 y baja la mediana a ~1,4-1,7 ms/decision
desde Python, a cambio de pasos 32 frente a 29; con sigma=0,03 baja
a 0,97/0,03. Una API de solo-velocidad sin transporte de humo
abarataria el caso dinamico; no existe en la 0.12 y no se toco el
motor.

### Veredicto actualizado

Imaginar con HexaTitan gana donde importa: en estatico, MPPI da
0,99-1,00 de exito, ~0 colisiones, 27-28 pasos y energia 0,59,
batiendo a A* en seguridad y energia y acercandose en pasos; en
dinamico, MPC/MPPI mantienen ~1,00/0,00 mientras A* cae a
0,70-0,85. El hibrido es el modo economico (energia 0,39, pasos 38).
Limites: dinamicas con pared movil aproximada en el solver, campo
congelado dentro del rollout, 20 escenas dinamicas (40 episodios por
celda, intervalos anchos), tiempos en VM compartida, MPPI sin
implementar en C todavia.

## Ruta 3D contra solver (fase 3, 0.14, 2026-12-21)
Autor: Didac. experimento3d.py: 24 escenas (18 estaticas con
1-2 obstaculos esfera/caja/capsula, 6 con un obstaculo movil
horizontal |V| 0,25-0,4), solver 48x24x48 (en 2D fueron 40
escenas; cada campo 3D cuesta 11-21 s en la VM), agente en el
campo del solver, ruido de posicion sigma=0,01, colision SDF
exacta 3D + suelo, 2 repeticiones por agente (n=48, moviles
n=12). Moviles: mundo = campo del solver en el marco del
obstaculo trasladado con el (aproximacion declarada), colision
en c+V*t; el planificador extrapola igual con Galileo 3D.

| agente | exito IC95 | colision | pasos | energia | dmin | ms/dec |
|---|---|---|---|---|---|---|
| reactivo | 0,69 [0,55,0,80] | 0,31 | 20 | 0,83 | 0,166 | 0,01 |
| A* 3D sin viento | 0,90 [0,78,0,95] | 0,10 | 25 | 1,02 | 0,163 | 11,9 |
| MPPI-HexaTitan | 1,00 [0,93,1,00] | 0,00 | 37 | 0,69 | 0,217 | 6,9 |
| MPPI-solver (cota) | 1,00 [0,93,1,00] | 0,00 | 35 | 0,68 | 0,215 | 3,4 |

MPPI imaginando con HexaTitan iguala a imaginar con el solver
en exito y energia, con -32% de energia y cero colisiones
frente a A*; el precio es pasos (37 frente a 25) y ms/decision
desde Python. En moviles los cuatro aciertan siempre: esas 6
escenas no discriminan (dmin medio 0,37). Imagen
trayectorias3d.png; datos resultados3d.json, escenas3d.json,
campos3d.npz (cache del solver).

## Demo en video (2026-12-21)
Autor: Didac. demo_video.py reejecuta la escena dinamica 18 guardada
(mundo=solver, MPPI solo consulta HexaTitan): A* mapa inicial choca en
el paso 19, MPPI-HexaTitan llega en 35 pasos con energia 0,80 y margen
0,15. Video demo_agente.mp4 (17,2 s, 1280x720) con campo del solver por
paso y particulas advectadas por ese campo, mas demo_agente.gif y
demo_agente_poster.png. Rotulos con el agregado dinamico medido: A*
inicial exito 0,72/colision 0,28, MPPI 1,00/0,00, energia mediana 0,58
(20 escenas x 2 repeticiones). Nada publicado.

## MPPI en C (2026-12-21)
Autor: Didac. `mppi_planner.c/.h` (MPPI K=64 H=8 contra libhexatitan
real, API ctypes: crear/destruir con pesos, preparar escena con
obstaculos Ex + Re + fluido_paso, reiniciar plan/semilla por episodio,
accion(p, fin)), bench en C puro en el mismo archivo
(`-DMPPI_BENCH_MAIN`, escena tipo de ai_planner.c) y
`experimento_mppi_c.py` con el mismo protocolo que el MPPI de
experimento3.py (40 escenas estaticas, mundo=solver, sigma 0,01/0,03,
2 repeticiones, ruido 10000*i+rep, semilla MPPI 1, actuacion 0,05;
datos en resultados_mppi_c.json). Esto cierra el pendiente "MPPI sin
implementar en C todavia" de arriba. Nada publicado; motor sin tocar.

| agente | exito | colision | pasos | energia | dmin | ms/dec |
|---|---:|---:|---:|---:|---:|---:|
| MPPI Python sigma=0,01 | 0,99 (79/80) | 0,01 | 27 | 0,59 | 0,162 | 2,37 |
| **MPPI C sigma=0,01** | **1,00 (80/80)** | **0,00** | 28 | 0,60 | 0,167 | **0,10** |
| MPPI Python sigma=0,03 | 1,00 (80/80) | 0,00 | 28 | 0,60 | 0,162 | 2,36 |
| **MPPI C sigma=0,03** | 0,99 (79/80) | 0,01 | 28 | 0,61 | 0,172 | **0,11** |
| MPC en C (solo bench, 256 consultas) | — | — | — | — | — | 0,0185 |

MPPI en C puro (bench sin ctypes, 512 consultas/decision):
~0,105 ms/decision (0,103-0,112 entre corridas); desde Python por
ctypes la mediana es 0,098-0,101 ms (sigma=0,01) y 0,105-0,106 ms
(sigma=0,03): la llamada ctypes es despreciable frente al calculo.
Frente a Python es ~23x mas barato por decision con las mismas
metricas dentro del ruido: la unica colision cambia de sigma
(Python la tiene con 0,01, C con 0,03), pasos +1 y energia +0,01
con sigma=0,01. No es una mejora de calidad, es la misma calidad
sin pagar Python. El MPC en C sigue siendo ~5x mas barato por
decision que MPPI-C (mitad de consultas y sin RNG), pero sus
metricas de episodio son las del MPC Python de arriba (0,97/0,00,
pasos 29, energia 0,80); no hay corrida de episodios del MPC en C.
Diagnostico de coste: sin RNG el bench baja a ~0,038 ms y sin
consultar viento a ~0,090 ms, o sea el gaussiano Box-Muller
(1024 muestras/decision) es ~2/3 del coste; un ziggurat lo
abarataria, no implementado.

Limites honestos: el RNG gaussiano en C es propio (splitmix64 +
Box-Muller), su secuencia difiere de numpy y por eso los resultados
no son identicos a Python ni deben leerse como mejores/peores con
80 episodios (una colision = 0,0125); tiempos en VM compartida
(el bench MPC-C remedido en la misma sesion dio 0,0248 ms frente a
los 0,0185 registrados, misma variabilidad cabe esperar aqui);
nada medido en el ordenador de Didac ni en Unity. Verificacion:
compila con -Wall -Wextra sin avisos, ASan/UBSan sobre el bench sin
avisos (libhexatitan.so no instrumentada), determinismo con la
misma semilla comprobado en 200 decisiones y max |a| = 0,900000.

## Nucleo metacognitivo (2026-12-21)
Autor: Didac. Detalle en `RESULTADOS_METACOGNITIVO.md`, codigo
`experimento_metacognitivo.py`, figura `trayectorias_metacognitivo.png`,
PDF `Nucleo_metacognitivo.pdf`. MPPI con nucleo de identidad (zona
prohibida SDF r=0,16 sobre la ruta, no es obstaculo fisico) y variante
meta con margen de seguridad que crece con el RMSE de campo segun n de
obstaculos, contra base sin identidad, 40 escenas, sigma 0,01/0,03 y
rafaga lateral no anunciada. Violaciones de identidad: base 0,56-0,57,
identidad 0,00-0,05 en calma pero 0,42 con rafaga, meta 0,00 en calma y
0,09 con rafaga. Precio de la cautela en calma: exito 0,90-0,93 frente
a 0,99-1,00, +6 pasos, +15-17% energia. No afirma conciencia: valores
explicitos en un coste, limites declarados en el archivo propio.
