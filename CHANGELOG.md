# Changelog
## 0.1.0 - 2026-12-20
- Motor combinado HexaBrain+TITAN v2 con API de juego y tests.

## 0.2.0 - 2026-12-20
- Campo supervisado: RMSE u 0.279->0.062, estela recuperada.
- Render sombreado, plugin Unity, benchmark y revision ASan/UBSan.

## 0.3.0 - 2026-12-20
- Velocidad del obstaculo: fluido_obstaculos_vel con transformacion
  de Galileo + rotacion; tests 9/9, ASan/UBSan OK.

## 0.4.0 - 2026-12-20
- Parches de mundo abierto con LOD (include/mundo.h): solo se simula
  cerca del jugador. Demo 8x8 parches: 7.56 ms/fotograma, 9 de 64 activos.

## 0.5.0 - 2026-12-20
- Presupuesto de parches: mundo_presupuesto (defecto 8); los cercanos simulan siempre y el anillo exterior alterna fotogramas con dt doble. Zona densa 16 parches: 12,53 -> 10,36 ms/fotograma aprox. en 1 hilo.

## 0.5.1 - 2026-12-20
- Buffers de ordenacion en el heap y qsort; halo solo en parches simulados; mundo_parches_en_radio estable frente a activos por fotograma.

## 0.6.0 - 2026-12-20
- Plugin Unity de mundo abierto: unity/HexaTitanMundo.cs con DllImport de mundo_* (crear, presupuesto, paso, emisores, obstaculos con velocidad, render, diagnostico de parches), cero asignaciones por fotograma. Simbolos verificados en la libreria compartida.

## 0.7.0 - 2026-12-20
- Prototipo 2.5D por capas: include/capas.h y src/capas.c, capas horizontales apiladas con flotacion y mezcla vertical, cadencia menor en capas altas y presupuesto por capa.

## 0.7.1 - 2026-12-20
- Correcciones de revision: tests sin fast-math, comprobacion NULL al activar parches, objetivo make lib, y evaluacion held-out (RMSE u 0,195 en configuraciones no vistas frente a 0,062 de ajuste).

## 0.8.0 - 2026-12-20
- Dataset ampliado (48 configs nuevas + 8 held-out separadas) y
  reentrenamiento con t aleatorio (invarianza a sin(2t), el fallo que
  limitaba la generalizacion) y penalizacion de divergencia
  lambda=0.1. Held-out RMSE u 0.2145 -> 0.0838; estela media
  -0.270 -> -0.031 (solver -0.015). Pesos 0.7.1 conservados en
  weights/hexa_weights_0.7.1.bin. Scripts: training/generar_dataset_v2.py,
  training/entrenar_v2.py, training/evaluar_heldout.py.

## 0.9.0 - 2026-12-20
- Bajo rango en C: fc2 factorizada W=A*B por experto, formato HXLR v1
  con cabecera; el cargador acepta tambien el formato denso historico.
  Ajuste fino factorizado (1500 epocas, perdida 0.8) frente a SVD:
  held-out RMSE u rango 16 0,0945 -> 0,0827 y rango 8 0,1876 -> 0,0850
  (denso 0,0838). Se integra rango 8 como pesos por defecto
  (43.292 B frente a 117.000 B): 746 -> 445 ns/punto Eco, rejilla 64
  3,23 -> 1,96 ms/fotograma, zona densa mundo 10,07 -> 5,87 ms
  (medianas de 5, 1 hilo VM). Denso 0.8 en
  weights/hexa_weights_0.8.0.bin, rango 16 en
  weights/hexa_weights_lr16.bin. fc1 factorizada descartada (held-out
  0,1655). Tests 14 CHECK, ASan/UBSan OK. Scripts:
  training/factorizar.py, bench/bench_infer.c, bench/bench_mundo.c.

## 0.9.1 - 2026-12-20
- Difusion del humo dimensionalmente coherente: el coeficiente del
  stencil escala con dt/h^2 (numero de difusion alpha=0.16 en la
  referencia dt=1/60 rejilla 64, donde el paso es identico al
  historico) y subpasos para alpha_sub<=0.20 reutilizando el campo
  de velocidad. Invarianza medida (bench/invarianza_dt.c, 5 s):
  area de humo 0.28..0.63 antes -> 0.49..0.52 despues entre
  dt 1/30-1/120 y rejillas 64/128; masa en G128 ~17% menor que en
  G64 (sigma no lineal no conserva masa, declarado). Coste G64
  igual (1.96 ms), G128 7.41 -> ~7.95 ms. Tests 15 CHECK con test
  de invarianza dt, ASan/UBSan OK, demo 0 penetraciones.

## 0.10.0 - 2026-12-20
- Obstaculos rectangulares (edificios, muros, placas) y PC como
  plataforma principal. Red v2 de 11 entradas (+tipo, ax, ay,
  angulo) inicializada desde los pesos bajo rango 0.9 con columnas
  nuevas a cero; formato HXLR v2 con input_dim, cargador compatible
  con HXLR v1 y denso historico. API fluido_obstaculos_rect/ex,
  mundo_obstaculos_rect/ex, capas_obstaculos_rect/ex y edificios en
  el plugin Unity; la API de circulos no cambia. SDF rectangular
  exacta, proyeccion dura, Galileo con angulo efectivo normalizado
  por simetria a [-pi/4,pi/4].
- Dataset rectangulos: 48 configs entrenamiento (canonicas de
  cuadrado/placa/edificio + geometria continua, aspecto hasta 7,5,
  22 giradas, Re realizado 20-354) + 8 held-out separadas
  (training/generar_dataset_rect.py). Entrenamiento circulos+
  rectangulos estratificado, t aleatorio, lambda_div=0.1, aumento
  por simetria especular en la variante final.
- Held-out: circulos RMSE u 0,0850 -> 0,0463; rectangulos 0,1880
  (red 0.9.1 solo con SDF) -> 0,1105, sin la config extrema
  0,081. Pesos por defecto rango 16 v2 (74.112 B); variante rango 8
  v2 (circulos 0,0527, rectangulos 0,1229) en
  weights/hexa_weights_rect8.bin; 0.9.1 conservada en
  weights/hexa_weights_0.9.1.bin.
- Configuracion PC medida (bench/bench_pc.c, medianas de 3, VM):
  parche mixto rejilla 128 10,10 ms/fotograma 1 hilo y 8,56 con 2;
  mundo denso presupuesto 16 9,03 ms 1 hilo y 8,35 con 2; 4 hilos
  empeora en la VM compartida. Conjunto caliente <3 MiB frente a
  L3 de PC de 32-96 MB. Tests 23 CHECK, ASan/UBSan OK, demo
  edificio rejilla 128 con 0 penetraciones.

## 0.11.0 - 2026-12-20
- Dataset dirigido de bloques grandes girados: 32 configs
  entrenamiento (area 0,041..0,088, angulo hasta +-0,785 cerrando
  el hueco con la normalizacion del motor, Re realizado 25..393)
  + 8 held-out separadas (area 0,043..0,083, |angulo| 0,36..0,76),
  sin tocar datasets ni held-outs anteriores
  (training/generar_dataset_rect_grande.py).
- Negativo documentado: reentrenar la red v2 de 11 entradas con
  los datos dirigidos mejora bloques grandes 0,2563->0,2097 pero
  degrada circulos 0,0463->0,0623 y rectangulos sin la config
  extrema 0,0812->0,1004 (infraajuste de representacion: la red
  debe sintetizar la rotacion al marco del obstaculo).
- Red v3 de 13 entradas: v2 + lx, ly coordenadas locales en el
  marco del obstaculo mas cercano (escaladas x0,5). Formato HXLR
  v3; cargador compatible con v2, v1 y denso historico. Init desde
  pesos 0.10 con columnas nuevas a cero (funcion inicial identica,
  verificado). Entrenamiento mezcla circulos+rectangulos+dirigidos
  estratificado, t aleatorio, lambda_div=0.1, simetria especular;
  rango 16 9000 epocas, rango 8 6000 (training/entrenar_v3.py,
  training/evaluar_bloques.py).
- Held-out mismo protocolo: bloques grandes girados RMSE u
  0,2563->0,1681 (peor 0,460->0,255, estela +0,093->-0,067 frente
  a -0,119 del solver); rectangulos 0,1105->0,0904 (sin extrema
  0,0812->0,0763); barrido de envolvente 0,2032->0,1559; circulos
  0,0463->0,0501 (+8%, declarado). Variante rango 8 v3: bloques
  grandes 0,1842, rectangulos 0,1028, circulos 0,0557.
- Pesos por defecto v3 rango 16 (77.232 B); variante v3 rango 8
  (52.656 B) en weights/hexa_weights_rect8.bin; pesos 0.10
  conservados en weights/hexa_weights_0.10.0.bin y
  weights/hexa_weights_rect8_0.10.0.bin. Tests 25 CHECK (incluye
  estela negativa tras bloque grande girado), ASan/UBSan OK, demo
  edificio 0 penetraciones. PC plataforma principal.

## 0.12.0 - 2026-12-21
Autor: Didac.
- Vorticidad en bloques grandes girados: diagnostico (exceso solo
  en la franja central de la estela, signo correcto solo 57%) y
  perdida de vorticidad en estela + divergencia con derivada total
  (la penalizacion heredada usaba derivada parcial y no penalizaba
  la divergencia real). Receta ganadora lambda_vort_estela=0,003 +
  lambda_div_total=0,003, 2000 epocas desde 0.11, con control
  lambda=0 y barridos documentados en docs/RESULTADOS.md.
  Held-out bloques: RMSE u 0,1681->0,1576, |vorticidad| estela
  1,244->1,020 (solver 0,571), estela -0,067->-0,095 (solver
  -0,119), divRMS 0,987->0,895; circulos 0,0501->0,0493,
  rectangulos 0,0904->0,0892. Receta repetida con 3 semillas:
  bloques 0,1577+-0,0001, vorticidad 1,018+-0,002. Variante
  rango 8 con la misma receta (bloques 0,1690). Pesos 0.11
  conservados en weights/hexa_weights_0.11.0.bin y
  weights/hexa_weights_rect8_0.11.0.bin.
- Negativos: vorticidad global (apenas mueve la estela), Huber
  delta 0,1/0,3 y weight decay 1e-4/1e-3 sin mejora clara frente
  a la receta; optimizacion de inferencia por acumuladores en
  bloque +8% mas lenta, revertida; difusion lineal sin sigma
  explota (sigma estabiliza el stencil).
- Mezcla multi-obstaculo ponderada por SDF (tau=0,15, solo donde
  sdf2-sdf1<0,35): escenas de 2 obstaculos contra solver RMSE u
  medio 0,245->0,220; coste +14..35% con 2-3 obstaculos por
  parche, identico con 1. Held-out espejo positivo 0,1533.
- Test ciego final 8+8+8 evaluado una sola vez: circulos 0,0428,
  rectangulos 0,1168, bloques 0,1456. Convergencia del solver
  128/192/256 y divRMS del solver (ratio red/solver 15-32x).
- Auditoria: emision por segundo (fluido/mundo/capas), guardas
  NULL/parametros, capas_obstaculos_rect/ex declaradas en
  capas.h, buffer de render de capas reutilizado, flotacion de
  capas escalada por dt, mapeo mundo->[-1,1] y emision por
  segundo en Unity, calibracion de masa de humo por rejilla
  (32..128: 1,61..1,65), conjunto caliente corregido ~4,3 MiB.
  Tests 32 CHECK, ASan/UBSan OK.

## 0.13.0 - 2026-12-21
- Modo volumen 3D integrado en el motor (elegido por Didac): el
  prototipo hexatitan3d fases 0-2 deja de ser carpeta separada.
  API publica include/volumen.h (crear/obstaculos esfera-caja-
  capsula con yaw/pitch/roll/reynolds/emitir por segundo/paso/
  velocidad-presion-humo en punto y por lotes/render de cortes
  RGBA), src/volumen.c con inferencia AVX2+FMA por despacho en
  tiempo de ejecucion y respaldo SSE2/escalar, alineacion 32 B,
  banda estrecha con campo cacheado, mezcla multi-obstaculo
  tau=0,25/umbral 0,35 (la demo del prototipo usaba tau=0,15;
  manda el valor calibrado contra el solver). Pesos fase 2 en
  weights/hexa_weights_3d.bin, fase 1 conservada.
- Plugin Unity unity/HexaTitanVolumen.cs: obstaculos desde
  Transform con rotacion completa, emisores, corte RGBA en
  textura (sin textura 3D, declarado), VelocidadEn/HumoEn,
  cero asignaciones por fotograma, simbolos verificados con
  nm -D (63 en libhexatitan.so); no verificado en editor real.
- Regresion desde la API integrada (bench/regresion3d.py):
  held-out fase 2 RMSE u 0,0652/v 0,0343/w 0,0225 (torch
  0,0646/0,0334/0,0219; diferencia por tanh racional), multi
  evaluacion u 0,1574 (fase 2 sin umbral 0,1577). Paridad
  SIMD/escalar 1,19e-06. Benchmark bench/bench_volumen.c
  24^3/32^3/48x24x48 1 y 2 hilos; demo demo/demo_volumen.c.
- Tests 41 CHECK (9 nuevos de volumen), ASan/UBSan OK, regresion
  2D en verde. Limites: sin Galileo 3D, campo estacionario,
  entrada uniforme, multi 0,158, caja pitch/roll 0,083,
  tiempos solo VM, sin validar en PC ni Unity real.

## 0.14.0 - 2026-12-21
- Galileo 3D (fase 3): volumen_obstaculos_ex con velocidad por
  obstaculo, marco del flujo relativo con vertical fijada, Re
  efectivo, correccion de capa de suelo delta=0,12, interior
  moviendose con el obstaculo; Unity pasa velocidad del
  Rigidbody y el puente acepta vx,vy,vz. Validado contra solver
  en el marco del obstaculo (6 escenas moviles): RMSE vectorial
  0,226 frente a 0,254 sin Galileo; peor en contra y en vertical.
- Ruta 3D validada contra solver (24 escenas, 6 moviles):
  MPPI-HexaTitan exito 1,00 y energia 0,69, igual que la cota
  MPPI-solver; A* 3D 0,90/1,02, reactivo 0,69/0,83.
- Tests 46 CHECK, ASan/UBSan OK, 64 simbolos en la libreria.
