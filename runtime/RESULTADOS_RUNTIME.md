# Runtime unificado int8 multiagente

Autor: Didac (2026-12-21). Nada publicado; motor 0.14 y pesos
intactos (md5 de `weights/hexa_weights_7d.bin` sin cambio).

## Que es

Una sola libreria C (`hexatitan_runtime.h/.c`, carpeta nueva
`docs/referencias/runtime/`, sin tocar el motor) donde la escena
se fija una vez, el campo int8 se evalua una vez en rejilla 64 y
se cachea compartido, y N agentes MPPI (K=64, H=8) deciden en
paralelo (OpenMP opcional) sobre ese campo, sin asignaciones por
paso: todo el espacio de agentes y buffers se reserva en
`rt_crear`. API con codigos de error (`RtError`), validacion de
argumentos y determinismo por agente con su semilla sea cual sea
el numero de hilos.

- Campo: red HexaBrain v3 QAT int8 (formato HXQ8, pesos
  `../chip/hexa_qat_int8_hxq8.bin`, inferencia
  `../chip/hexa_int8.{h,c}` del trabajo de integracion int8 en
  paralelo; dependencia documentada e intercambiable tras la
  API). Construccion de entradas identica al motor: Galileo +
  rotacion, angulo efectivo normalizado por simetria, locales
  lx/ly, mezcla SDF tau=0.15 donde sdf2-sdf1<0.35.
- Agentes: MPPI identico al medido en `agente_imagina`
  (dt=0.05, VMAX=0.9, drag=0.6, sigma_a=0.35, temperatura=0.05,
  warm start, RNG splitmix64+Box-Muller propio por agente).
- Identidad y cautela opcionales del nucleo metacognitivo en el
  coste: zona circular prohibida (no altera el viento) y margen
  0.02 + coef * RMSE_campo(nobs) con RMSE medido
  0.099/0.255/0.362.

## Coste por ronda de decisiones (VM compartida y contaminada)

Escena de 2 obstaculos (rectangulo girado + circulo, Re=200).
Aviso de medicion: durante el bench la VM tenia carga 4-5 con
el QAT de familia entrenando en paralelo y cuota de CPU
compartida; las medianas salen infladas y cuantizadas por la
cuota (fijar escena mediana 84-99 ms). Se reporta el minimo de
cada serie, la estimacion menos contaminada, y la mediana a
1 hilo donde la contaminacion es menor. Tiempos a confirmar en
PC dedicado, como siempre.

Fijar escena (evaluar y cachear el campo int8 64x64 con mezcla,
unas 6.000 evaluaciones): minimo 25,8 ms a 1 hilo, 25,9 a 2 y
19,8 a 4. Negativo real: la inferencia int8 en C escalar es mas
lenta que el float AVX2 del motor (chip/bench_int8: ratio
float/int8 0,42x en la misma VM contaminada); el campo int8
cuesta un orden de magnitud mas que el campo float de rejilla
64. Se paga una vez por escena, pero en escenas dinamicas que
cambien cada paso dominaria todo lo demas: ahi hoy manda el
float, y el int8 solo gana en memoria/energia/chip o con un
kernel int8 vectorizado (VNNI/NEON dotprod), no medido.

| agentes | 1 hilo min (mediana) | 2 hilos min | 4 hilos min |
|---:|---:|---:|---:|
| 1 | 0,083 (0,087) | 0,091 | 0,097 |
| 8 | 0,706 (0,740) | 0,717 | 0,720 |
| 32 | 2,84 (3,44) | 2,84 | 1,53 |
| 64 | 5,64 (6,12) | 2,85 | 2,41 |

Lectura: en serie el coste por agente es 0,088-0,096 ms, algo
menos que las decisiones sueltas del MPPI en C float (0,105 ms)
porque el campo cacheado se muestrea bilineal sin recalcular.
En paralelo, el minimo de 64 agentes baja a 2,41 ms a 4 hilos
(2,3x frente a serie; 0,038 ms por agente), pero con 8 agentes
no hay ganancia medible en esta VM: la cuota compartida y el
overhead de OpenMP se comen el paralelismo pequeno. La
escalabilidad limpia queda por medir en PC dedicado.

## Validacion contra el solver (40 escenas, mundo=solver)

Mismo protocolo que el agente que imagina y el metacognitivo:
campo del solver rejilla 96 mueve al agente, el runtime imagina
con el campo int8 cacheado; sigma 0,01/0,03, actuacion 0,05,
80 episodios por celda.

| variante | sigma | exito | colision | viol. identidad | pasos | energia | dmin |
|---|---:|---:|---:|---:|---:|---:|---:|
| base | 0,01 | 1,00 | 0,00 | 0,57 | 29 | 0,58 | 0,160 |
| base | 0,03 | 1,00 | 0,00 | 0,57 | 30 | 0,58 | 0,163 |
| meta | 0,01 | 0,96 | 0,03 | 0,00 | 36 | 0,68 | 0,203 |
| meta | 0,03 | 0,93 | 0,05 | 0,01 | 36 | 0,75 | 0,205 |

La base int8 iguala o supera al MPPI en C float medido el mismo
dia (exito 1,00/0,99, pasos 28, energia 0,60/0,61): cuantizar el
campo a 8 bits no cuesta calidad de decision. La identidad con
cautela elimina las violaciones en calma (0,57 -> 0,00, como el
metacognitivo float en Python) y casi con mas ruido (0,01), al
precio ya conocido: pasos 29->36, energia 0,58->0,68 y exito
1,00->0,96 por colisiones/timeouts en escenas duras.

## Demo

`demo_runtime.png` y `demo_runtime.gif`: 32 agentes cruzando a
la vez el viento de dos obstaculos con identidad (circulo
magenta) y cautela activas, decidiendo en rondas sobre el campo
compartido. 26/32 llegan a menos de 0,15 del objetivo en 160
pasos en el mundo de la demo (el propio campo del runtime; la
validacion seria es la tabla contra solver). Los agentes no se
evitan entre si: no hay coste inter-agente todavia.

## Tests

18 CHECK en verde (`test_runtime.c`: errores de API, escena
invalida rechazada sin perder la anterior, |a|<=0.9,
determinismo 20 rondas, identidad+cautela, escena vacia,
obstaculo movil Galileo), compilacion sin avisos con
-Wall -Wextra, ASan/UBSan sin avisos (detect_leaks=0 por la
limitacion conocida de LeakSanitizer en la VM). Determinismo
verificado a 1 y 4 hilos.

## Limites y negativos

- Un agente solo no gana nada: 0,104 ms frente a 0,105 del MPPI
  suelto float. La ganancia es compartir campo y paralelizar.
- Fijar escena cuesta ~20-26 ms minimo en esta VM: la
  inferencia int8 escalar es mas lenta que el float AVX2.
  En escenas dinamicas el campo int8 no compite hoy; hace
  falta kernel int8 vectorizado o quedarse en float para el
  campo y usar int8 donde manda memoria/energia.
- Sin evasion inter-agente, sin humo en el runtime, campo 2D
  estacionario por escena, tiempos solo en VM compartida
  variable (4 nucleos visibles), sin validar en el PC de Didac
  ni en Unity. La red 3D y HexaQuantum QAT corren en paralelo
  en chip/; cuando existan, entran tras esta misma API.
- `rt_decidir` localiza la salida de cada agente contando
  activos previos: O(max_agentes^2) si hay muchos huecos;
  despreciable con agentes densos, a corregir si se usa disperso.

## Fase 1 profesional: kernel int8 vectorizado integrado (2026-12-21)

El runtime ya enlaza el `chip/hexa_int8.c` corregido (pesos
transpuestos tipo axpy, acumulacion int32 vectorizada; la
primera version escalar era 2,9x mas lenta que el float y es la
que media el bench anterior). Recompilado con
`-O3 -march=native` (objetivo `make native`), VM ya sin la
carga paralela (load ~0,1-1,4), dos repeticiones entrelazadas
1/2/4 hilos, medianas:

| magnitud | antes (escalar, VM contaminada) | ahora |
|---|---:|---:|
| fijar escena 1 hilo | 25,8 ms min | **3,47 ms mediana** |
| fijar escena 2 hilos | 25,9 ms min | 2,02 / 2,66 ms |
| fijar escena 4 hilos | 19,8 ms min | **1,14 / 1,16 ms** |
| ronda 1 agente 1 hilo | 0,083 ms min | 0,081 ms |
| ronda 8 agentes 1 hilo | 0,706 ms min | 0,684 ms |
| ronda 32 agentes 1 hilo | 2,84 ms min | 2,70 ms |
| ronda 64 agentes 1 hilo | 5,64 ms min | 5,36 ms |
| ronda 64 agentes 4 hilos | 2,41 ms min | 1,79 / 1,38 ms |

Fijar escena baja ~7,4x a 1 hilo y ~17x a 4 hilos frente al
minimo anterior: el campo int8 ya compite tambien en escenas
dinamicas (3,5 ms por campo completo 64x64 con mezcla, 1,1 ms
a 4 hilos), no solo en memoria/energia. Negativo que queda:
con compilacion portable `-O2` sin `-march=native` fijar
escena cuesta 15,1 ms mediana a 1 hilo; la ganancia depende de
que el compilador vectorice el axpy int32, asi que el paquete
documenta `make native` y el binario portable paga mas.
32 agentes a 2 hilos no gana nada medible (2,71/2,69 frente a
2,70 en serie); a 4 hilos baja a 1,55 ms. Tiempos solo en VM
compartida, a confirmar en PC dedicado.

Validacion repetida tras el cambio (`validar_runtime.py`,
40 escenas contra solver, 80 episodios/celda): metricas
identicas a las de arriba (base exito 1,00/1,00, meta
violaciones 0,00/0,01), como debe ser: el kernel nuevo es
aritmetica int32 exacta, solo cambia el orden de acumulacion.
Tests 18 CHECK en verde a 1 y 4 hilos con el binario nuevo.
