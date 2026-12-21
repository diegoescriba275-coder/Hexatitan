# Puente HexaTitan <-> LLM: resultados

Autor de la idea: **Didac** (2026-12-21). Implementación y medición:
Muse, sobre HexaTitan 0.12 real (`libhexatitan.so`, `fluido_*`) y el
planificador MPPI/híbrido del agente que imagina. Motor intacto
(`make test` en verde), nada publicado.

## Qué se construyó

`hexatitan_tool.py`: instancia persistente con lock (8 hilos en el
test de concurrencia sin errores), validación con límites claros y
despachador `ejecutar()` que nunca lanza. Cinco herramientas:
`fijar_escena`, `consultar_campo` (lote de puntos), `simular_humo`,
`planificar_ruta` (MPPI rápido / híbrido A*+MPPI económico) y
`evaluar_seguridad`. Toda respuesta JSON trae números medidos, `ms`
e incertidumbre con el error de campo medido contra el solver
(RMSE 0,099/0,255/0,362 con 1/2/3 obstáculos). `tools.json` trae los
esquemas tool-calling y el prompt de sistema; `README.md` el bucle
para conectarlo a un LLM real sin claves en el repo.

## Batería conversacional (16 preguntas, demo local sin API)

Despachador simple por palabras clave en el papel del LLM; respuestas
compuestas solo con números de la herramienta. Tiempos en VM
compartida, mediana 16,7 ms por pregunta.

| pregunta (resumen) | herramienta | ms | resultado medido |
|---|---|---:|---|
| viento tras el edificio (0.4, 0) | consultar_campo | 3,3 | vx=-0,116 (recirculación), entrada 0,968 |
| humo delante del edificio, 5 s | simular_humo | 479 | masa 0,071, centro (0,362, -0,02), alcance 0,968 |
| ¿llega el gas a (0.8, 0.6)? | simular_humo | 1.778 | sonda 0,0053 frente a 0,0056 en (0.8, -0.4) |
| dron entre dos obstáculos | planificar_ruta rápido | 204 | éxito, 39 pasos, energía 0,742, dmin 0,078 |
| dron gastando mínima energía | planificar_ruta económico | 209 | éxito, 46 pasos, energía 0,542 |
| ¿seguro en (0.45, 0.45)? | evaluar_seguridad | 3,6 | seguro, distancia 0,335 |
| ¿segura la ruta recta por el centro? | evaluar_seguridad | 5,2 | colisión, distancia -0,148 |
| humo emitido en la estela | simular_humo | 595 | sonda en la estela 0,083, centro (0,389, -0,021) |
| obstáculo móvil hacia arriba | planificar_ruta rápido | 277 | éxito, 25 pasos, energía 0,477, dmin 0,25 |
| viento en las esquinas | consultar_campo | 1,7 | entrada ~1,0; salida 1,80-1,88 (artefacto de borde) |
| estela con Re=60 | consultar_campo | 1,6 | vx=-0,122, parecida a Re=200 (-0,116) |
| dos chimeneas a la vez | simular_humo | 897 | masa 0,069, centro (0,286, 0,065) |
| flujo 3D sobre el tejado | rechazo | 0,0 | puente 2D, se declara el límite |
| toxicidad/reacción del CO | rechazo | 0,0 | sin química, solo transporte escalar |
| Reynolds 100000 | fijar_escena | 0,0 | rechazado: fuera de [20, 400] |
| presión y temperatura | rechazo | 0,0 | API 0.12 sin presión ni termodinámica |

12 preguntas respondidas con números medidos y 4 rechazadas
declarando el límite en vez de inventar.

## Hallazgos al construirlo

- `fluido_velocidad` devuelve cero hasta `fluido_paso` (ya conocido):
  el puente calcula la rejilla al fijar la escena.
- `fluido_fijar_humo` solo **sube** el valor: no puede borrar humo.
  `simular_humo` recrea la instancia para partir de cero; sin eso el
  humo de preguntas anteriores contaminaba las siguientes.
- El transporte da concentraciones negativas por sobreoscilación de
  la difusión sigma en gradientes fuertes (mínimo crudo -0,15 a 5 s):
  el resumen recorta a cero y declara el mínimo crudo. Sin recortar,
  la masa se cancelaba (0,003 frente a 0,071 recortada).
- El pico de concentración satura (~0,15) y se acumula hacia las
  esquinas de salida: artefacto de borde. Centro de masa, masa y
  sondas son la parte fiable; el pico se da como orientativo.
- En las esquinas de salida la red da vx 1,8-1,9 frente a 1,0 de
  entrada: el campo de borde es la zona menos fiable.
- Coste: campo/seguridad 1-5 ms y ruta ~200 ms por pregunta desde
  Python; humo 0,5-1,8 s porque `fluido_paso` recalcula el campo en
  cada paso. Con dt=1/20 (la difusión escala con dt) masa y centro
  difieren <3 % frente a 1/60 con ~2,5× menos coste. Una API de
  solo-velocidad o de transporte sin recalcular campo abarataría el
  humo; no existe en la 0.12 y no se tocó el motor.
- El modo económico inicial (híbrido discreto) gastaba más que el
  rápido en la escena de la demo (0,97 frente a 0,74); se cambió a
  MPPI guiado por A* sin coste de tiempo y con energía cara:
  0,542 frente a 0,742, a cambio de 46 pasos frente a 39.

## Límites honestos

2D y dominio acotado [-1,1]² con flujo de entrada fijo; campo
cuasi-estacionario (obstáculos móviles por Galileo aproximado);
Reynolds aceptado [20, 400] y medido [50, 300]; error de campo
0,099-0,362 según obstáculos y sin medir con más de 3; sin presión,
temperatura ni química; la ruta se simula en el campo HexaTitan (en
el experimento contra solver MPPI dio éxito 0,99-1,00); el
despachador de la demo es por palabras clave, no un LLM: con un LLM
real la elección de herramienta la hace el modelo con `tools.json`.

## Veredicto

El puente funciona: una IA conversacional puede consultar el cerebro
físico en milisegundos (campo y seguridad), planificar rutas en
~200 ms y simular humo en ~1 s, citando números con su incertidumbre
y rechazando lo que sale del alcance. Es la pieza que faltaba entre
el motor y un LLM: no lo hace más inteligente, le da física medible
en vez de física memorizada.

## Servidor MCP (idea de Didac, 2026-12-21)
Didac trajo un fragmento de servidor MCP con @mcp.tool (consultar_campo_fisico
y planificar_navegacion_ia sobre la API real, SDF exacta). Revision: la idea
es la buena (MCP es el estandar para conectar herramientas a clientes LLM),
pero el fragmento esta incompleto (faltan imports, _cargar_obstaculos y la
creacion del motor), usa motor global sin lock ni validacion, MPC discreto
inferior al MPPI medido y respuestas sin incertidumbre. Integrado como
servidor_mcp.py: MCP por stdio sin dependencias (initialize, tools/list,
tools/call) exponiendo las cinco herramientas del puente ya medido. Probado
con JSON-RPC real: initialize con autoria de Didac, 5 herramientas listadas,
fijar_escena 2,6 ms y consultar_campo 0,46 ms con incertidumbre incluida.

## Herramientas de decision (elegidas por Didac, 2026-12-21)

De medir a decidir: tres herramientas nuevas en el puente y en el
servidor MCP (8 en total), con incertidumbre en cada respuesta y la
escena base restaurada al terminar.

- `comparar_escenarios`: base + hasta 8 variantes (obstaculos,
  Reynolds o emisores) en una metrica (concentracion en sonda, masa
  en zona, velocidad en punto, energia de ruta, distancia minima de
  ruta o distancia segura), tabla ordenada con diferencia absoluta y
  porcentual frente a base. Valor None si la ruta no tuvo exito.
- `optimizar`: mejor valor de un parametro (angulo de obstaculo,
  posicion x/y de barrera o de emisor; Reynolds no) para una
  metrica, busqueda gruesa de 9 puntos + 2 rondas de refinado local,
  presupuesto declarado (defecto 19, maximo 25 evaluaciones) y curva
  completa de valores probados en la respuesta. Es el optimo de la
  busqueda en el rango, no un optimo global garantizado.
- `zona_segura`: tiempo de llegada del humo a una rejilla de sondas
  (defecto 9x9) con umbral de concentracion declarado y puntos que
  quedan limpios tras T segundos, con mejores refugios.

### Bateria de decision (6 preguntas nuevas, 22 en total)

| pregunta (resumen) | herramienta | ms | resultado medido |
|---|---|---:|---|
| ¿girar el edificio +-0,4 rad reduce el humo en (0.5, 0)? | comparar | 1.716 | no: base 0,000533; girado +47 % y +52 % |
| ¿donde pongo la chimenea en y para la escuela (0.5, 0.3)? | optimizar | 5.995 | y=-0,6 (borde del rango), concentracion 8e-06, 12 evaluaciones |
| ¿que angulo minimiza el humo tras el edificio? | optimizar | 5.408 | 0,131 rad, concentracion 0,000153 a 4 s, 13 evaluaciones |
| escape en (-0.6, 0), ¿donde refugiarse a 8 s? | zona_segura | 1.394 | 54/81 puntos limpios con umbral 0,01; refugios en x=0,9 |
| ¿mover la barrera a x=0,3 ahorra energia al dron? | comparar | 1.574 | no: x=-0,3 da 0,955 (-5,4 %); x=0,3 la ruta no tuvo exito |
| ¿en que x la barrera maximiza la distancia segura? | optimizar | 5.300 | x=0,175, distancia minima 0,078, 11 evaluaciones |

Tiempos por herramienta en esta VM: comparar con metrica de campo
~20 ms y con humo/ruta 1,5-2,5 s (cada variante simula); optimizar
con campo ~0,1 s y con humo/ruta 5-6 s (11-13 evaluaciones);
zona_segura 0,6 s a 5 s simulados y 1,4 s a 8 s. La bateria completa
de 22 preguntas: mediana 220 ms, maximo 6,0 s.

Hallazgo al integrar en MCP: `zona_segura` devolvia booleanos de
numpy no serializables a JSON y el servidor MCP caia al responder;
corregido y con test de serializacion. La concentracion en sonda se
redondea ahora a 6 decimales: a 4, las comparaciones de humo
empataban a 0,0000 y no decidian nada.

Limites de las herramientas de decision: coste de `simular_humo`
por variante/evaluacion (~0,5 s a 4-6 s simulados) acota variantes
(8) y presupuesto (25); optimo local de la busqueda en el rango, con
optimos en el borde del rango cuando la metrica es monotona (la
chimenea); umbral de llegada arbitrario y declarado, otro umbral da
otros tiempos y otros refugios; la energia/distancia de ruta se
simula en el campo HexaTitan, no en el solver; diferencias pequenas
frente a base pueden estar dentro del error de campo declarado.

## Diagrama de flujo traido por Didac (2026-12-21) y revision
Usuario -> LLM traduce a JSON -> servidor MCP -> libhexatitan (MoE+SDF+MPC)
-> trayectoria/energia/margen -> LLM responde. El flujo es el construido.
Matices: el puente ctypes no es cero coste (consulta de campo 0,46 ms por
MCP; decision MPC en C 0,0185 ms; ruta completa MPPI ~200 ms desde Python);
la traduccion palabras->coordenadas del LLM es el punto fragil y por eso el
puente valida entradas y devuelve incertidumbre; la respuesta final debe
citar numeros de la herramienta, no adornarlos.

## Herramientas 3D (elegidas por Didac, 2026-12-21)

El puente deja de rechazar el flujo sobre el tejado: cuatro
herramientas nuevas sobre el prototipo 3D fase 2
(`hexatitan3d/red3d_f2_s0`), tambien en el servidor MCP (12 en
total, verificado por JSON-RPC real). Motor 0.12 y prototipo
intactos (`make test` en verde), nada publicado.

- `fijar_escena_3d`: esfera/caja/capsula con yaw/pitch/roll en la
  envolvente entrenada (yaw +-0,7; pitch/roll caja +-0,6, capsula
  +-0,7), en suelo (base y=-1) o suspendidos, Reynolds [30, 300]
  validado y rechazado fuera. Velocidad del obstaculo rechazada:
  sin Galileo 3D. Hasta 4 obstaculos (multi medido con 2).
- `consultar_campo_3d`: vx,vy,vz, presion relativa y SDF exacta 3D
  por lote de puntos [x,y,z], con proyeccion dura dentro de
  obstaculo y suelo. Incertidumbre por tipo: general ciego 0,062,
  capsula 0,051, caja pitch/roll 0,083, multi 0,158 (RMSE u).
- `simular_humo_3d`: transporte semi-lagrangiano en voxeles
  32x16x32 sobre el campo estacionario evaluado una vez, difusion
  leve, resumen masa/centro/alcance/sondas. Transporte del
  prototipo, no validado contra solver.
- `planificar_ruta_3d`: MPPI H=8 K=48 adaptado a 3D con arrastre,
  suelo como colision; exito/colision/pasos/energia/distancia
  minima/altura maxima. Sin validar contra solver (en 2D MPPI dio
  exito 0,99-1,00 contra solver).

Inferencia en numpy desde el .bin HX3D, sin torch: paridad contra
torch (venv) 7,4e-07 en 4.096 entradas; coste ~3,7 us/punto en
lote agrupando por experto frente a 0,84 us/punto del C AVX2 de
fase 0. Primera consulta ~11 ms incluyendo carga de pesos;
despues campo 3D 0,3-0,7 ms, ruta 3D 150-280 ms, humo 3D ~250 ms
a 5 s simulados (VM compartida).

### Bateria 3D (7 preguntas nuevas, 28 en total)

| pregunta (resumen) | herramienta | ms | resultado medido |
|---|---|---:|---|
| viento sobre el tejado (0.1, 0.05, 0) | consultar_campo_3d | 10,9 | vx=0,948 vy=0,097; estela vx=-0,124 |
| dron sobre el edificio | planificar_ruta_3d | 210 | exito, 27 pasos, energia 0,541, dmin 0,219 |
| viento tras capsula inclinada pitch 0,5 | consultar_campo_3d | 0,4 | vx=0,173, rapidez 0,179, RMSE 0,051 |
| dron entre dos edificios | planificar_ruta_3d | 279 | exito, 28 pasos, energia 0,548, dmin 0,136, RMSE 0,158 |
| humo delante del edificio en 3D, 5 s | simular_humo_3d | 250 | masa 0,0106, centro (0,127, -0,012, 0,003) |
| aire sobre esfera suspendida | consultar_campo_3d | 0,5 | vy=+0,071 sobre ella; estela vx=-0,121 |
| edificio 3D con Reynolds 100000 | fijar_escena_3d | 0,0 | rechazado: fuera de [30, 300] |

18 tests en verde (6 nuevos 3D: campo tejado/estela/interior,
incertidumbre por tipo, humo, ruta, errores, sin escena). La
bateria completa de 28 preguntas: mediana 223 ms, maximo 8,0 s
(las de decision 2D con humo).

Limites honestos del 3D en el puente: prototipo fase 2, un
obstaculo entrenado y multi por mezcla SDF tau=0,25 (error 0,158,
2,5x el de uno; con mas de 2 sin medir), sin Galileo 3D, suelo
plano y=-1, entrada uniforme sin capa limite atmosferica, campo
estacionario, Reynolds nominal 30-300, presion relativa en
unidades del modelo (sin presion absoluta ni temperatura),
transporte de humo y MPPI 3D sin validar contra solver, tiempos
solo en VM compartida. Siguen rechazandose quimica/toxicidad,
temperatura, presion absoluta y Reynolds fuera de rango.

## Fase 3 (0.14): Galileo 3D y ruta validada, 2026-12-21
Autor: Didac. fijar_escena_3d acepta vx,vy,vz (|V|<=1) con la
misma transformacion Galileo 3D del motor (marco del flujo
relativo con vertical fijada, Re efectivo, correccion de capa
de suelo delta=0,12); dentro del solido la velocidad es la del
obstaculo. planificar_ruta_3d extrapola los centros c+V*t en el
rollout y en la colision. Incertidumbre con obstaculo movil:
RMSE u 0,182, media de 6 escenas contra solver en el marco del
obstaculo (bench/validar_galileo3d.py; vectorial 0,226 frente a
0,254 sin Galileo; peor en contra del flujo y en vertical).
Ruta 3D validada contra solver (agente_imagina/experimento3d.py,
24 escenas, 6 moviles, n=48): MPPI-HexaTitan exito 1,00
IC95[0,93,1,00], colisiones 0,00, pasos 37, energia 0,69,
6,9 ms/decision desde Python; cota MPPI-solver 1,00/0,68;
A* 3D sin viento 0,90, colisiones 0,10, energia 1,02; reactivo
0,69/0,83. En moviles todos aciertan (escenas faciles, dmin
0,37). Limites: multi movil sin validar, suelo aproximado con
vy, campo estacionario en el marco del obstaculo, tiempos VM.
