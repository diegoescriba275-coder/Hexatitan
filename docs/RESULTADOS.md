# Resultados HexaTitan
## Campo supervisado (2026-12-20)
Dataset: 26 configuraciones del solver NS (geometria fina, Re grueso),
training/dataset.npz. Entrenamiento 4000 epocas desde pesos Eco v2,
perdida MSE con peso extra en estela y banda SDF.
- RMSE u medio en 26 configuraciones: 0.279 -> 0.062
- Estela Re=100: predicha -0.060 frente a referencia -0.081 (recirculacion recuperada)
- Estela Re=20: 0.156 frente a 0.167 (sin recirculacion, correcto)
- Pesos anteriores conservados en weights/hexa_weights_v2.bin
## Rendimiento (VM 4 vCPU, 1 hilo, 4096 particulas)
- Rejilla 64: 3.14 ms/fotograma; rejilla 128: 12.49 ms/fotograma
- Demo 600 fotogramas: 3.11 ms/fotograma, 0 penetraciones
## Revision final
- make test: 6/6 OK, 0 avisos -Wall -Wextra
- ASan+UBSan: tests OK sin errores

## Velocidad del obstaculo 0.3 (2026-12-20)
Transformacion de Galileo + rotacion al marco del obstaculo, sin
reentrenar: flujo relativo (1-vx,-vy), Reynolds escalado por su modulo.
- Obstaculo con vy=0.5: dentro el fluido se mueve con el (vy>0.25),
  campo lejano sigue (1,0), estela inclinada vx=-0.462 vy=0.654.
- Coste: 3.21 ms/fotograma rejilla 64 (antes 3.14).

## Parches mundo abierto 0.4 (2026-12-20)
Mapa 8x8 parches de 2 unidades (16x16), jugador recorriendo la diagonal,
radio activo 4.5, LOD rejilla 48 cerca / 24 lejos.
- 7.56 ms/fotograma en 1 hilo, 9 de 64 parches activos.
- El coste crece con lo visible, no con el tamano del mapa.

## Correcciones de revision (0.7.1)
- El RMSE 0,062 es error de ajuste sobre las 26 configuraciones de entrenamiento. En 4 configuraciones held-out nuevas (geometria y Re no vistos: Re 35-320) el RMSE de u medio es 0,195. La generalizacion es peor que el ajuste; hacen falta mas configuraciones.
- El dataset usa Re nominal 20, 40, 100 y 250; 500 es solo el clamp del codigo. Re nominal no es Re de diametro: Re_D = 2r*Re.
- La referencia es el solver propio a 128x128 sin estudio de convergencia.
- Tests compilados sin -ffast-math para que isfinite tenga sentido. Conteo actual: 12 CHECK.
- Activar un parche asigna memoria y lee pesos de disco; "sin asignaciones por fotograma" vale para el paso estacionario, no para la activacion. Anadida comprobacion NULL.
- La difusion del humo no escala con dt: con deltaTime variable cambia el aspecto. (Corregido en 0.9.1, ver seccion final.)
- Tiempos medidos solo en x86, 1 hilo, VM compartida; "apto para movil" no esta medido y se retira.
- El entrenamiento supervisado actual no tiene residuo PDE: llamarlo PINN es herencia del diseno original, no del script actual.
- Makefile genera libhexatitan.so con `make lib`. HexaTitan.cs espera posiciones en [-1,1]; mapear desde mundo es responsabilidad del juego.

## Generalizacion 0.8.0 (2026-12-20)
Dataset ampliado: 48 configs nuevas (geometria continua cx -0.35..0.25,
cy -0.35..0.35, r 0.121..0.270; Re log-uniforme, realizado 23.8..337.9)
en training/dataset_v2.npz, mas 8 held-out separadas en
training/heldout.npz (Re 20..284, incluye Re=100 y Re=20 con geometria
no vista). Entrenamiento sobre 74 configs (26 antiguas + 48 nuevas).

Hallazgo clave: el entrenamiento anterior fijaba t=0.7 (sin(2t)=0.985)
mientras el motor C evalua con sin(2t) variable desde 0. Al muestrear
t aleatorio la perdida inicial salta a 0.165 y el campo aprende
invarianza temporal. Sin ese cambio, reentrenar con mas datos empeoraba
el held-out (0.223 sin divergencia, 0.2225 con lambda_div=0.1, frente
a 0.2145 de los pesos 0.7.1).

Held-out (8 configs, mismo protocolo ctypes, rejilla 64, paso dt=1/60):
- Pesos 0.7.1: RMSE u medio 0.2145; estela media pred -0.270 vs solver
  -0.015; |vorticidad| estela 0.803 vs 1.091; divergencia RMS 0.407.
  Re=100: RMSE 0.193, estela -0.301 vs -0.045. Re=20: RMSE 0.223,
  estela -0.066 vs 0.131.
- Nuevos sin divergencia (4000 epocas, t aleatorio): RMSE 0.0837;
  estela -0.031; |vort| 1.025; div RMS 0.228.
- Nuevos con lambda_div=0.1 (autograd du/dx+dv/dy fuera del
  obstaculo): RMSE 0.0838; estela -0.031; |vort| 1.019; div RMS 0.222.
  Re=100: RMSE 0.043, estela -0.053 vs -0.045. Re=20: RMSE 0.102,
  estela 0.137 vs 0.131.
Empate en RMSE entre variantes; se integra la de divergencia por menor
div RMS. Pesos anteriores conservados en weights/hexa_weights_0.7.1.bin.
make test: todo OK (12 CHECK).

Limites: held-out de solo 8 configs del mismo solver propio 128x128 sin
estudio de convergencia; Re realizado maximo 338 en entrenamiento
(objetivo log-uniforme 20-400); la divergencia RMS en el motor (0.222)
sigue lejos de cero, en parte por la proyeccion SDF y el muestreo.

## Perdida hibrida PDE + datos (probada, no integrada, 2026-12-20)
Desde los pesos 0.8.0, 2000 epocas lr 2e-4 coseno, misma semilla y
lotes: perdida de datos de la 0.8 (74 configs, t aleatorio, Eco+0.3Full,
lambda_div=0.1) + lambda_pde * residuo Navier-Stokes estacionario
(u.grad u + grad p - nu lap u, nu=1/Re nominal) por autograd sobre Eco,
1024 puntos de colocacion por epoca, muestreo estratificado (40% banda
SDF, 30% estela, 30% uniforme, sdf>0.02). Scripts:
training/entrenar_hibrido.py, training/evaluar_residuo_heldout.py.
Escala inicial medida: residuo MSE estratificado 2.19 frente a perdida
de datos 0.025, por eso lambda 0.003 y 0.03 y no 0.1 (dominaria 10:1).
Sin calibre de presion media cero: el solver fija p=0 a la salida y la
media de p del dataset es ~0.19, no cero.

Held-out 8 configs, mismo protocolo ctypes rejilla 64 dt=1/60; residuo
RMS por autograd, 4000 puntos/config identicos para todos (solver FD
0.080):
- 0.8.0:        RMSE u 0.0838, estela -0.031, |vort| 1.019, divRMS 0.222,
  residuo estratificado 1.470, uniforme 0.534.
- Control lambda_pde=0 (seguir solo con datos): RMSE u 0.0830,
  estela -0.031, |vort| 1.030, divRMS 0.213, residuo 1.439 / 0.521.
- Hibrido lambda_pde=0.003: RMSE u 0.0842, estela -0.031, |vort| 0.984,
  divRMS 0.205, residuo 0.826 / 0.349.
- Hibrido lambda_pde=0.03: RMSE u 0.0884, estela -0.031, |vort| 0.938,
  divRMS 0.205, residuo 0.544 / 0.283.
(solver: estela -0.015, |vort| 1.091)

Conclusion: el termino PDE si funciona como regularizador fisico
(residuo estratificado -44% con lambda=0.003 y -63% con 0.03, divRMS
0.222->0.205), pero a costa de RMSE u y de vorticidad en estela, y el
control sin PDE mejora el RMSE por si solo. No hay mejora clara en
held-out, asi que NO se integra: los pesos siguen siendo los 0.8.0.
Candidatos y logs conservados en training/hexa_hib_* y
training/entrenar_hib_*.log. Limites: un solo arranque (desde 0.8,
2000 epocas), residuo estacionario frente a snapshots del solver que a
Re_D alto pueden no ser estacionarios, y el residuo sigue muy por
encima del FD del solver (0.54-0.83 frente a 0.08 estratificado).

## Bajo rango en C 0.9.0 (2026-12-20)
Inferencia factorizada de fc2 (64x64) por experto, W ~= A*B, formato
HXLR v1 con cabecera (magic, version, rank1, rank2, n_floats); el
cargador acepta tambien el formato denso historico sin cabecera y la
API publica no cambia. fc1 factorizada (rank1=4) se implemento en el
formato pero se descarta: SVD held-out RMSE u 0,1655 y ganancia de
tiempo ~2%, dentro del ruido. Script: training/factorizar.py.
Ajuste fino: entrenar todos los parametros con fc2 ya factorizada,
perdida de datos 0.8 (74 configs, t aleatorio, Eco+0.3Full,
lambda_div=0.1), 1500 epocas lr 3e-4 coseno desde la SVD.

Held-out 8 configs, mismo protocolo ctypes rejilla 64 dt=1/60
(solver: estela -0,015, |vort| 1,091):
- Denso 0.8.0:      RMSE u 0,0838, estela -0,031, |vort| 1,019, divRMS 0,222
- SVD rango 16:     RMSE u 0,0945, estela -0,053, |vort| 1,150, divRMS 0,323
- SVD rango 8:      RMSE u 0,1876, estela +0,115, |vort| 1,602, divRMS 0,458
- Ajuste rango 16:  RMSE u 0,0827, estela -0,031, |vort| 1,010, divRMS 0,222
- Ajuste rango 8:   RMSE u 0,0850, estela -0,031, |vort| 1,009, divRMS 0,280
El ajuste fino factorizado gana de calle a la SVD pelada: rango 16
iguala/mejora al denso y rango 8 degrada solo +0,0012 de RMSE
(a costa de divRMS 0,222 -> 0,280, declarado).

Rendimiento (1 hilo VM, mediana de 5 corridas entrelazadas;
bench/bench_infer.c, bench/bench.c, bench/bench_mundo.c). Ojo: en la
misma pasada se vectorizo la tanh de fc1 y el axpy de fc1, que tambien
acelera al denso (de ~751 a ~746 ns/punto medidos antes/despues, dentro
del ruido de la VM); la comparacion de abajo es con el mismo codigo:
- Denso:        746 ns/punto Eco, 3,23 ms rejilla 64, 13,11 ms rejilla
  128, 10,07 ms zona densa mundo (16 en radio, 12 simulados)
- Rango 16 aj.: 527 ns/punto (-29%), 2,32 ms (-28%), 8,94 ms (-32%),
  7,05 ms zona densa (-30%)
- Rango 8 aj.:  445 ns/punto (-40%), 1,96 ms (-39%), 7,41 ms (-43%),
  5,87 ms zona densa (-42%)
Clave de implementacion: acumuladores de la proyeccion A en registros
SSE; con tmp en memoria la cadena store->load hacia el bajo rango mas
lento que el denso (medido 785 frente a 765 ns/punto).

Se integra rango 8 ajustado como pesos por defecto
(weights/hexa_weights_7d.bin, 43.292 B frente a 117.000 B densos,
-63% de tamano). Denso 0.8 conservado en weights/hexa_weights_0.8.0.bin
y rango 16 en weights/hexa_weights_lr16.bin (67.868 B) por si se
prefiere calidad maxima. Tests: 14 CHECK (carga factorizada y paridad
RMS 0,0234 frente al denso), ASan/UBSan sin avisos.

Limites: tiempos de VM compartida (dispersion entre corridas ~10%);
NEON escrito pero no compilado ni medido; el ajuste fino entreno
todos los parametros, asi que parte de la mejora de rango 16 puede ser
simplemente mas entrenamiento (el control denso de la hibrida llego a
0,0830); divRMS de rango 8 peor que el denso.

## Difusion que escala con dt y rejilla 0.9.1 (2026-12-20)
Problema medido antes (bench/invarianza_dt.c: misma escena, obstaculo
(0,0.1,r=0.25), emisor continuo con tasa por segundo constante, 5 s
simulados, metricas en malla comun 256x256):
- G64:  dt1/30 masa 1.6615 area>0.05 0.4036 | dt1/60 1.6182 / 0.5052
        | dt1/120 1.4337 / 0.6258
- G128: dt1/30 masa 1.8536 area 0.2825 | dt1/60 1.7868 / 0.2975
        | dt1/120 1.5255 / 0.4069
El area de humo variaba 2.2x entre combinaciones; maximo 5.06..7.07.

Correccion en src/fluido.c: se interpreta el termino historico
0.08*sigma(2*lap) (dt=1/60, G64) como difusion explicita con numero
de difusion alpha=D*dt/h^2=0.16, es decir D=0.16*h0^2/dt0 ~= 0.00968
dom^2/s con h0=2/63. Ahora alpha escala con dt/h^2 y el coeficiente
es alpha/2, que reproduce exactamente el paso historico en la
referencia. La mezcla reservoir 0.75/0.25 se mantiene por subpaso
(velocidad efectiva 0.75*u independiente de dt en primer orden).
Estabilidad: subpasos para alpha_sub<=0.20 (limite explicito 0.25;
tambien acota el CFL), reutilizando el campo de velocidad, tope 64
subpasos; dt<=0 no transporta. Escalar tambien el argumento de sigma
por (h0/h)^2 se probo y empeora G128 (area 0.24, satura y mata la
difusion): el argumento queda en unidades de celda.

Despues, misma medicion:
- G64:  dt1/30 masa 1.6070 area 0.5042 | dt1/60 1.6182 / 0.5052
        | dt1/120 1.5656 / 0.5232
- G128: dt1/30 masa 1.3558 area 0.4905 | dt1/60 1.3448 / 0.4967
        | dt1/120 1.3482 / 0.4969
Radio RMS 0.595..0.598 y centroide casi identicos en las 6
combinaciones; la referencia G64 dt1/60 es identica a antes
(1.6182 / 0.5052 / max 5.971). Invarianza en dt dentro de cada
rejilla: masa +-3.5%, area +-4%. Entre rejillas el area/radio/
centroide coinciden; la masa integral en G128 es ~17% menor y el
maximo ~15% menor (5.09 frente a 5.97): el termino sigma no lineal
no conserva masa y crea mas en rejilla gruesa, donde lap es mayor.
Estabilidad con dt grande: finito y acotado hasta dt=1 s en ambas
rejillas (con el tope de 64 subpasos la precision degrada por encima
de dt~0.25 s; no es un regimen de juego). Coste: G64 igual
(1.96 ms/fotograma), G128 7.41 -> ~7.95 ms (+7%, 4 subpasos de
transporte; medianas VM 1 hilo). Beneficio lateral: el anillo
exterior de mundo abierto (dt doble) y las capas 2.5D (cadencia con
dt multiplicado) ahora difunden igual que el resto.
Tests: 15 CHECK (nuevo test de invarianza dt 1/30-1/120, masa
5341.8/5367.8/5212.7 y area 0.392/0.392/0.388 a 2 s), ASan/UBSan
sin avisos, demo 600 fotogramas 0 penetraciones.
Limites: la emision sigue siendo por llamada (fluido_emitir anade
cantidad por llamada; para tasa constante hay que escalarla con dt
desde el juego); masa no conservada exactamente entre rejillas por
la no linealidad sigma; D fisico fijado por calibracion historica,
no medido contra un fluido real.

## Obstaculos rectangulares y PC principal (0.10.0)

Diseno: red v2 de 11 entradas (historicas 7 + tipo, semianchos
ax/ay, angulo respecto al flujo), MoE Eco Top-1 y fc2 bajo rango
como en 0.9, inicializada desde los pesos rango 16/8 de 0.9
expandiendo gate/fc1 con columnas nuevas a cero (funcion inicial
sobre circulos identica a 0.9). Formato HXLR v2 (cabecera con
input_dim); cargador acepta HXLR v1 y denso historico. API nueva
fluido_obstaculos_rect/ex, mundo_obstaculos_rect/ex,
capas_obstaculos_rect/ex, edificios en Unity (semianchos desde
localScale/2, angulo desde eulerAngles.z); API de circulos intacta.
SDF rectangular exacta con normal exterior y proyeccion dura.
Galileo+rotacion: angulo efectivo = angulo - atan2(flujo relativo),
normalizado por simetria del rectangulo (periodo pi, pi/2
intercambia ax/ay) a [-pi/4,pi/4], dentro del rango entrenado.
Mundo: rectangulos en coordenadas de mundo enrutados a parches con
ax/ay escalados por 2/tam_parche y radio envolvente sqrt(ax^2+ay^2).

Datos: solver generalizado a rectangulo girado
(training/generar_dataset_rect.py, mascara solida rotada, guardado
incremental). 48 configs entrenamiento: 8 canonicas (cuadrado
Re100/Re20, placa vertical, placa horizontal, edificio alto, bloque
ancho, cuadrado girado, rectangulo girado) + 20 alineadas + 20
giradas aleatorias; cx -0,315..0,192, cy -0,324..0,328, ax 0,04..0,35,
ay 0,040..0,30, aspecto hasta 7,5, angulo -0,58..0,56 (22 giradas),
Re log-uniforme 20-400 realizado 20..354. Held-out rectangulos 8
configs separadas (4 alineadas, 4 giradas, Re 20..250), nunca en
entrenamiento. Entrenamiento (training/entrenar_rect.py): 74
circulos + 48 rectangulos, lotes estratificados mitad/mitad, t
aleatorio, perdida de datos 0.8 con peso en estela y banda SDF,
Eco+0.3 Full, lambda_div=0.1. Rango 16: 2500 epocas lr 5e-4 +
1200 de ajuste con aumento por simetria especular (y, ny, angulo y
v cambian de signo en mitad del lote) lr 2e-4. Rango 8: 2500
epocas equivalentes con aumento (1000 + reanudacion 1500 tras
reinicio de la VM, desde checkpoint).

Held-out, mismo protocolo (rejilla 64, dt 1/60, ctypes):

| Pesos | RMSE u circ | Estela circ (solver -0,015) | RMSE u rect | Estela rect (solver 0,145) | vort rect (solver 1,316) | divRMS rect |
|---|---:|---:|---:|---:|---:|---:|
| 0.9.1 rango 8 (solo SDF rect) | 0,0850 | -0,031 | 0,1880 | 0,045 | 0,878 | 0,837 |
| v2 rango 8 | 0,0527 | -0,021 | 0,1229 | 0,238 | 1,233 | 0,653 |
| v2 rango 16 | 0,0484 | -0,033 | 0,1099 | 0,234 | 0,905 | 0,622 |
| v2 rango 16 + simetria (defecto) | 0,0463 | -0,036 | 0,1105 | 0,226 | 0,854 | 0,623 |

La config held-out rect2 (ax 0,252 ay 0,301 angulo -0,57 Re 100,
bloqueo enorme, umax del solver 2,21) da RMSE 0,316 y domina la
media; sin ella, rectangulos 0,081. Dar a la red ax/ay=r tambien en
circulos mejoro los circulos (0,0850 -> 0,0463 con mas epocas).
Integrado: defecto rango 16 v2 (74.112 B), variante rango 8 v2
(49.536 B) en weights/hexa_weights_rect8.bin, 0.9.1 conservada en
weights/hexa_weights_0.9.1.bin. El test historico de paridad contra
el denso 0.8 ya no aplica (modelo reentrenado, RMS de diferencia
0,0908); se comprueba carga de los cuatro formatos y cordura.

PC principal, medido con bench/bench_pc.c (medianas de 3, VM
compartida 4 vCPU, 4096 particulas):

| Configuracion | 1 hilo | 2 hilos |
|---|---:|---:|
| Parche mixto circulo+edificio rejilla 64 | 2,72 ms | 2,21 ms |
| Parche mixto rejilla 128 (calidad PC) | 10,10 ms | 8,56 ms |
| Mundo denso presupuesto 8 (12 simulados) | 7,78 ms | 6,69 ms |
| Mundo denso presupuesto 16 (16 simulados) | 9,03 ms | 8,35 ms |

Con 4 hilos la VM compartida empeora (rejilla 128 11,29 ms, mundo
presupuesto 16 12,34 ms) por contencion del hipervisor; no
extrapolar a PC dedicado. Conjunto caliente: pesos 72,4 KiB,
parche rejilla 128 ~960 KiB, 16 parches LOD48 ~2,2 MiB, total
mundo denso <3 MiB frente a L3 de PC de 32-96 MB (estimacion de
buffers, no medicion de cache con perf). Demo demo/demo_rect.c
(edificio + placa girada + circulo movil, 600 fotogramas):
rejilla 128 11,24 ms/fotograma y rejilla 64 3,49 ms en corrida
unica, 0 penetraciones en el edificio. Tests 23 CHECK en verde,
ASan/UBSan sin avisos.

Limitaciones 0.10: held-out rectangulos de solo 8 configs del mismo
solver propio 128x128 sin convergencia; bloque grande muy girado
extrapola mal (0,316); vorticidad en estela rectangular
infraestimada (0,854 frente a 1,316) y divRMS 0,623; esquinas
agudas con separacion fija del solver; angulo entrenado
-0,58..0,56 rad antes de normalizar por simetria; Galileo con
varios obstaculos a distinta velocidad sigue aproximado; mundo y
capas ven el obstaculo mas cercano por parche; plugin Unity con
edificios no verificado en editor real; tiempos de VM compartida,
confirmar en PC dedicado con L3/hilos reales. Movil: rejilla 64 +
rango 8 + presupuesto bajo, modos termicos no implementados.

## Bloques grandes girados y red v3 (0.11.0)

Diagnostico previo (envolvente 0.10): el fallo en bloques grandes
girados era extrapolacion angulo x tamano. Ninguna config de
entrenamiento 0.10 combinaba area ax*ay>0,04 con rotacion (mayor
area girada 0,0346) y el motor normaliza el angulo efectivo a
+-pi/4=+-0,785 mientras el entrenamiento cubria +-0,58. La config
rect2 (area 0,076, angulo -0,57) daba RMSE u 0,316, estela con signo
cambiado y cizalla inventada.

Dataset dirigido nuevo (training/generar_dataset_rect_grande.py,
guardado incremental, sin tocar datasets ni held-outs anteriores):
32 configs entrenamiento + 8 held-out separadas por configuracion
completa (distancia minima normalizada held-out/entrenamiento
0,712). Entrenamiento: area 0,0411..0,0882, ax 0,148..0,336,
ay 0,151..0,339, angulo -0,785..0,785 (incluye esquinas exactas
+-pi/4, cerrando el hueco motor/entrenamiento), cx -0,292..0,142,
cy -0,291..0,265, Re log-uniforme realizado 25..393. Cobertura
conjunta area x |angulo| con celdas pobladas en los tres tramos de
angulo para area 0,04..0,07 y en |angulo|>0,45 para area
0,07..0,088. Held-out nuevo: area 0,0434..0,0827, |angulo|
0,363..0,757 (todos negativos; el aumento por simetria especular
cubre el signo positivo), Re 20..296. Mismo solver 128x128 sin
estudio de convergencia; snapshot verificado estacionario
(RMSE entre t=12 y t=13 de 0,0013 en la peor config).

Primer intento, negativo documentado: reentrenar la red v2 de 11
entradas desde 0.10 mezclando circulos+rectangulos+dirigidos
(training/entrenar_rect_grande.py). Con 1/2 del lote dirigido
mejoro bloques grandes 0,2563->0,1971 en 750 epocas pero degrado
circulos 0,0463->0,0938 (olvido). Con lote reequilibrado
3/8+3/8+1/4 y peso 0,5 en el grupo dirigido, 3000 epocas:
bloques grandes 0,2097 pero circulos 0,0623 y rectangulos sin
rect2 0,1004. El error de ajuste en el train dirigido era 0,254,
parecido al held-out: infraajuste de representacion, no brecha de
generalizacion. La red v2 recibe x, y y angulo y debe sintetizar
la rotacion al marco del obstaculo; con bloques grandes girados
no puede. La sopa de pesos 0.10/dirigido solo recorria la misma
frontera de compromiso.

Red v3 (0.11): 13 entradas = v2 + lx, ly, coordenadas locales del
punto en el marco del obstaculo mas cercano (relativas a su
centro, giradas -angulo_efectivo, escaladas x0,5; en circulos,
relativas al centro). Formato HXLR v3 con input_dim=13; el
cargador acepta v3, v2, v1 y denso historico. Inicializada desde
los pesos 0.10 con las columnas nuevas a cero: funcion inicial
identica a 0.10, verificado reproduciendo exactamente las cinco
medias held-out de la baseline antes de entrenar. Entrenamiento
(training/entrenar_v3.py): mezcla circulos 74 + rectangulos 48 +
bloques grandes girados 32, lotes estratificados 3/8+3/8+1/4 con
peso 0,5 en el grupo dirigido, t aleatorio, Eco+0,3 Full,
lambda_div=0,1, simetria especular (ly cambia de signo). Rango 16:
9000 epocas en tres ciclos coseno (lr 2e-4, 1e-4, 5e-5). Rango 8:
6000 epocas (lr 2e-4, 1e-4) desde los pesos rango 8 de 0.10.

Held-out, mismo protocolo (rejilla 64, dt 1/60, ctypes,
training/evaluar_bloques.py). RMSE u medio y peor config:

| Conjunto (n) | 0.10 v2 rango 16 | v2 dirigido (negativo) | 0.11 v3 rango 16 |
|---|---:|---:|---:|
| Circulos (8) | 0,0463 (peor 0,071) | 0,0623 | 0,0501 (peor 0,080) |
| Rectangulos (8) | 0,1105 (peor 0,316) | 0,1182 | 0,0904 (peor 0,189) |
| Rectangulos sin rect2 (7) | 0,0812 (peor 0,099) | 0,1004 | 0,0763 (peor 0,096) |
| Bloques grandes girados (8) | 0,2563 (peor 0,460) | 0,2097 | 0,1681 (peor 0,255) |
| Barrido envolvente (12) | 0,2032 (peor 0,316) | 0,2007 | 0,1559 (peor 0,189) |

Detalle 0.11 frente a 0.10: bloques grandes girados -34% de RMSE
y peor config 0,460->0,255; estela media -0,067 frente a -0,119
del solver (0.10: +0,093, signo equivocado); |vorticidad| en
estela 1,244 frente a 0,571 (0.10: 2,417; sigue 2,2x por encima);
divRMS 0,987 (0.10: 1,132). Rectangulos -18%, sin rect2 -6%,
estela 0,154 frente a 0,145, |vorticidad| 1,263 frente a 1,316,
divRMS 0,571. Circulos +8% (0,0463->0,0501), degradacion pequena
declarada; estela -0,035 frente a -0,015, divRMS 0,242.

Envolvente actualizada: el hueco de angulo esta cerrado
(entrenado hasta +-0,785 = limite de normalizacion del motor) y
los bloques grandes girados pasan de no fiables a utilizables con
cautela: RMSE medio 0,168 y peor 0,255 en held-out, estela con
signo correcto, pero vorticidad aun muy por encima del solver y
divRMS ~1,0, lejos de cero. Edificios alineados y girados
pequenos/medianos siguen siendo la zona fiable (0,076 sin la
config extrema). No usar el campo de un bloque grande girado para
precision fina de gameplay sin margen.

Variante v3 rango 8 (52.656 B), mismo protocolo: circulos
0,0557, rectangulos 0,1028 (sin rect2 0,0887), bloques grandes
girados 0,1842 (peor 0,280, estela -0,062), barrido 0,1658.
Coste: en la sesion de integracion la VM compartida iba ~2,4x mas
lenta que en la sesion 0.10 para todos los pesos (parche mixto
rejilla 128 1 hilo: 0.10 v2 23,25 ms, 0.11 v3 rango 16 24,91 ms,
v3 rango 8 21,97 ms, corridas unicas entrelazadas); el coste extra
de las dos entradas v3 es pequeno frente al ruido de la VM y los
tiempos absolutos no son comparables entre sesiones. Demo
edificio 600 fotogramas rejilla 128: 0 penetraciones. Tests
25 CHECK en verde, ASan/UBSan sin avisos.

Integrado como 0.11.0: pesos por defecto v3 rango 16 (77.232 B)
en weights/hexa_weights_7d.bin; variante v3 rango 8 en
weights/hexa_weights_rect8.bin; pesos 0.10 conservados en
weights/hexa_weights_0.10.0.bin (rango 16 v2) y
weights/hexa_weights_rect8_0.10.0.bin (rango 8 v2). PC sigue
siendo la plataforma principal; movil con rejilla 64 + rango 8.
Limitaciones: held-outs de 8 configs del mismo solver propio sin
convergencia; held-out dirigido con angulos solo negativos;
circulos degradan un 8%; Galileo con varios obstaculos a distinta
velocidad aproximado; mundo/capas ven el obstaculo mas cercano
por parche; Unity y tiempos reales pendientes del PC de Didac.

## Vorticidad en bloques grandes y auditoria completa (0.12.0, 2026-12-21)
Autor: Didac. Baseline 0.11 reproducido exacto mismo protocolo
antes de tocar nada (training/evaluacion_baseline011_repro.log).

### Diagnostico
El exceso de |vorticidad| de bloques grandes (1,244 frente a
0,571 del solver) esta solo en la franja central de la estela
(ratio 2,18; banda SDF 0-0,05 ratio 0,84; esquinas 0,97; aguas
abajo 1,03). Signo de vorticidad correcto en estela solo 57%
(rectangulos 77%, circulos 90%): cizalla inventada de alta
frecuencia parcial (suavizar 3x3 baja a 0,992, aun 1,75x).
Hallazgo: la penalizacion de divergencia heredada (lambda=0,1)
deriva respecto a x,y manteniendo fijas sdf/normal/lx/ly
(derivada parcial): su MSE en entrenamiento ~0,004 mientras la
divergencia real en bloques es 0,987. No penalizaba la real.

### Barridos (un mecanismo por corrida, control lambda=0, mismo
### presupuesto 2000 epocas lr 1e-4 desde 0.11, semilla fija)
Formato: circulos / rectangulos / bloques RMSE u, estela bloques,
|vort| bloques (solver 0,571), divRMS bloques.
- 0.11: 0,0501 / 0,0904 / 0,1681, -0,067, 1,244, 0,987.
- Control lambda=0: 0,0476 / 0,0880 / 0,1591, -0,100, 1,159,
  0,950. Seguir entrenando ya mejora todo; todo lo demas se mide
  contra este control, no contra 0.11.
- Vorticidad global lambda 0,003/0,01/0,03: vort estela apenas se
  mueve (1,150/1,147/1,153); la dominan las zonas de pared.
- Vorticidad solo estela lambda=0,01: vort 0,944 pero bloques
  0,1617 y circulos 0,0505. Divergencia total lambda=0,01/0,03:
  divRMS 0,800/0,685 pero vort sube a 1,174/1,213.
- Ganadora lambda_vort_estela=0,003 + lambda_div_total=0,003:
  0,0493 / 0,0892 (sin extrema 0,0742) / 0,1576 (peor 0,235),
  estela -0,095 (solver -0,119), vort 1,020 (ratio 2,2x->1,8x),
  divRMS 0,895. Barrido envolvente 0,1490, vort 0,944.
- Sopas de pesos: ninguna supera a la ganadora en conjunto.
- Huber delta 0,1/0,3 sobre la receta: bloques 0,1656/0,1615,
  sin mejora. Weight decay 1e-4: 0,1579 vort 1,032; 1e-3 degrada
  (circulos 0,0570). Negativos documentados; las corridas
  Huber/WD se reanudaron desde checkpoint de epoca 1000 tras un
  reinicio de la VM (semilla no restaurada).
- Receta ganadora con 3 semillas: circulos 0,0493+-0,0001,
  rectangulos 0,0891+-0,0001, bloques 0,1577+-0,0001, vort
  1,018+-0,002, divRMS 0,895+-0,001. Dispersion de semilla
  despreciable frente a las diferencias entre variantes; la
  degradacion de circulos de 0.11 (+8%) no era ruido de semilla
  de este ajuste fino, aunque sigue sin dispersion de
  entrenamiento completo.
- Rango 8 con la receta: 0,0532 / 0,1008 / 0,1690, vort 1,185.
- Pesos integrados: rango 16 ganadora (77.232 B) por defecto,
  rango 8 (52.656 B) en weights/hexa_weights_rect8.bin; 0.11
  conservados. Evaluacion de los pesos integrados reproduce la
  tabla.

### Auditoria fallo -> corregido / no corregible
1. Circulos +8% en 0.11: parcialmente recuperado 0,0501->0,0493
   (control lambda=0 llega a 0,0476; la receta cuesta algo de
   circulos a cambio de vorticidad/divergencia en bloques).
2. divRMS: bloques 0,987->0,895, rectangulos 0,571->0,524.
   divRMS del solver en las mismas configs: 0,016 circulos,
   0,023 rectangulos, 0,028 bloques; ratio red/solver 15x/23x/32x.
   Lejos de cero: no corregido del todo, frontera medida arriba
   (lambda_div_total mayor baja divRMS pero sube vorticidad).
3. Estela bloques -0,067->-0,095 frente a -0,119 del solver.
4. Held-out espejo positivo generado (angulos +0,36..+0,76,
   reflejo verificado exacto contra solver en 2 configs):
   0.11 RMSE 0,1626; 0.12 RMSE 0,1533, vort 1,108/0,550.
   Simetria se sostiene.
5. Convergencia solver 128/192/256: RMSE u 128 vs 256 = 0,0103
   circulo, 0,0186 rectangulo alineado, 0,0237 bloque grande;
   red frente a 256: 0,036/0,083/0,244. La referencia 128 tiene
   error propio ~1/3 a 1/10 del de la red; estela y vorticidad
   del solver estables entre mallas.
6. Masa de humo entre rejillas: calibracion de emision por
   rejilla (G/64)^0,25 sobre 64, ^0,12 bajo 64. Masa a 5 s
   dt=1/60: 32/48/64/128 = 1,634/1,608/1,636/1,650 (antes
   1,787/1,683/1,649/1,390). Difusion lineal sin sigma explota:
   sigma estabiliza el stencil. Calibracion de una escena, no
   conservacion exacta.
7. Emision por segundo: fluido_emitir_por_segundo,
   mundo_emitir_por_segundo, capas_emitir_por_segundo (API nueva,
   la antigua no cambia), con test de equivalencia.
8. Multi-obstaculo: mezcla ponderada por SDF exp(-sdf/0,15),
   solo donde sdf2-sdf1<0,35. Escenas de 2 obstaculos contra
   solver (tandem, lado a lado, circulo+edificio, dos bloques):
   RMSE u medio 0,245 (mas cercano, 0.11) -> 0,220 (0.12),
   mejora en las 4 escenas. Coste medianas entrelazadas VM
   1 hilo, mismo sesion: parche mixto G64 2,79->3,63 ms, G128
   10,80->14,55; mundo denso presupuesto 8 8,12->9,63,
   presupuesto 16 9,52->10,84. Con 1 obstaculo identico.
   Galileo con varios obstaculos a distinta velocidad sigue
   aproximado.
9. Entrada temporal sin(2t) sin coseno: variacion del campo
   entre sin(2t)=-1..1 RMS 0,005-0,009, RMSE frente a solver
   cambia <0,003. Invarianza aprendida; coseno innecesario, no
   se integra red v4 por esto.
10. Coste v3: optimizacion de inferencia por acumuladores en
    bloque medida +8% mas lenta (820->889 ns/punto, medianas
    entrelazadas), revertida. Inferencia queda como 0.11.
11. Codigo/docs: capas_obstaculos_rect/ex no estaban declaradas
    en capas.h (corregido); guardas NULL/parametros en
    crear/paso/emitir/render de fluido/mundo/capas; buffer de
    render de capas reutilizado (antes malloc por fotograma);
    flotacion entre capas escalada por dt (antes por llamada);
    Unity HexaTitan.cs mapea mundo->[-1,1] con centroParche/
    tamParche, emite por segundo y limpia obstaculos retirados;
    conjunto caliente corregido: 29 arrays float + 1 int por
    celda, parche G128 1.920 KiB, mundo denso ~4,3 MiB (antes se
    afirmaba <3 MiB con 14 arrays); docs/MOTOR.md reescrito;
    conteo de tests unificado: 32 CHECK en 0.12.
12. Test ciego final (revision externa): 8 circulos + 8
    rectangulos + 8 bloques nuevos, evaluado una sola vez sobre
    la version integrada y no usado para elegir variantes:
    circulos RMSE u 0,0428 (peor 0,061), rectangulos 0,1168
    (peor 0,175; dominan rectangulos muy pequenos/finos a Re
    alto, area <0,01, envolvente debil nueva), bloques 0,1456
    (peor 0,197), estela bloques -0,115 frente a -0,135,
    |vort| bloques 0,985 frente a 0,527. Los held-out historicos
    ya guiaban decisiones; este ciego es la cifra honesta.
No corregibles en esta VM: validacion en Unity real, tiempos en
PC de Didac, publicacion en GitHub (pendiente su seleccion de
repositorios). Tiempos de esta seccion: medianas de 3-5 corridas
entrelazadas en VM compartida variable, nunca corrida unica.

## 0.13.0 - modo volumen 3D integrado (2026-12-21)
Autor: Didac. El prototipo hexatitan3d (fases 0-2, puerta contra
2.5D pasada: ciego u 0,059 frente a 0,330) se integra como modo
del mismo motor sin tocar la API ni los pesos 2D. Detalle del
prototipo y sus metricas por tipo en hexatitan3d/RESULTADOS3D.md.

### Decisiones de integracion (y negativos)
- API nueva include/volumen.h en vez de extender fluido.h: el
  dominio, el suelo y la envolvente 3D son distintos y mezclar
  firmas habria roto la claridad de la API 2D. Mismo estilo:
  crear/destruir/obstaculos/reynolds/emitir por segundo/paso/
  consulta/render, sin asignaciones por fotograma.
- Mezcla multi-obstaculo tau=0,25 con umbral 0,35: es el valor
  calibrado en fase 2 (calibracion 0,1341 con umbral frente a
  0,1336 sin el). La demo del prototipo traia tau=0,15 por
  defecto, heredado de la mezcla 2D de la 0.12; no se usa.
- Banda estrecha generalizada: la demo tenia la caja de estela
  fija para su escena (x>-0,2, |z|<0,6, y<0,25); en el motor es
  por obstaculo (x>cx-ax, |z-cz|<az+0,35, y<cy+ay+0,2) mas
  sdf<0,2. Banda en la escena demo 48x24x48: 17.163/55.296
  voxeles con 2 obstaculos (prototipo: 15.332 con su caja fija).
- Campo cacheado: el campo 3D es estacionario (sin(2t)=0,
  invarianza entrenada con t aleatorio), asi que volumen_paso
  solo transporta y el campo se recalcula al cambiar obstaculos
  o Re. Reenviar obstaculos identicos (Unity cada fotograma) no
  recalcula. Las consultas por punto/lote evaluan la red exacta
  sin banda: la banda solo aproxima el transporte en rejilla.
- AVX2+FMA por despacho en tiempo de ejecucion (target
  attribute + __builtin_cpu_supports), no compilando toda la
  libreria con -mavx2: un PC sin AVX2 usa SSE2/escalar en vez
  de estrellarse. Paridad SIMD/escalar 1,19e-06 en 20.000
  entradas, igual que en el prototipo.
- Unity sin textura 3D: corte RGBA en Texture2D + consultas
  VelocidadEn/HumoEn. Volume rendering queda fuera; declarado
  en el plugin. Rotacion completa descompuesta a yaw/pitch/roll
  con z motor = -z Unity para conservar orientacion.
- Negativo: la tanh racional de C cuesta un poco de precision
  frente a la tanh exacta de torch (abajo). Se mantiene por
  coste y paridad con el resto del motor; el efecto es ~1%.

### Regresion desde la API integrada (bench/regresion3d.py)
Held-out fase 2 (8 configs; el ciego no se reutiliza) evaluado
con volumen_campo_lote sobre la rejilla del solver 64x32x64:
RMSE u 0,0652 (peor 0,1056), v 0,0343, w 0,0225. Torch fase 2:
0,0646 (peor 0,1051), 0,0334, 0,0219. Multi-obstaculo escenas
de evaluacion 4-7 con mezcla tau=0,25/umbral 0,35: u 0,1574,
v 0,0600, w 0,0470; fase 2 sin umbral: 0,1577/0,0643/0,0477.
La integracion reproduce las metricas del prototipo.

### Coste (VM compartida, medianas entrelazadas de 7,
### bench/bench_volumen.c; confirmar en PC dedicado)
| rejilla | campo 1 obs 1h/2h | campo 2 mezcla 1h/2h | transporte 1h/2h |
|---|---|---|---|
| 24^3 | 3,0/1,5 ms | 6,0/3,4-3,7 ms | 0,24/0,13 ms/paso |
| 32^3 | 7,8-8,0/4,0-5,7 ms | 14,3-14,5/8,9-11,6 ms | 0,59-0,60/0,32-0,41 |
| 48x24x48 | 11,9/5,9-6,3 ms | 23,1-23,2/13,1-14,4 ms | 0,99-1,07/0,56-0,99 |
Banda 48x24x48: 12.697/55.296 voxeles con 1 obstaculo,
17.163 con 2. Consulta por lote 2 obstaculos: 1.307 ns/punto
1 hilo, 733-873 con 2. El campo se paga solo al cambiar la
escena; por fotograma queda el transporte. Demo
demo/demo_volumen.c: edificio + capsula, penacho sobre el
tejado (vx=1,035, vy=0,235 sobre el tejado; estela vx=0,370),
0 voxeles con humo dentro del solido, demo_volumen.png.

### Verificacion y limites
Tests 41 CHECK (32 de 2D en verde + 9 de volumen: carga/guardas,
paridad, tejado/estela, proyeccion capsula, campo lejano y Re
recortado, lote=punto, mezcla finita, humo sin penetracion,
render de corte), ASan/UBSan sin avisos, compilacion sin
avisos, 63 simbolos en libhexatitan.so con los 9 que importa
HexaTitanVolumen.cs verificados por nm -D.
Limites que quedan: sin Galileo 3D, campo estacionario sin
desprendimiento transitorio, entrada uniforme sin perfil de
capa limite, suelo plano y=-1, Re 30..300, multi-obstaculo
error 0,158 (~2,5x un obstaculo), caja pitch/roll 0,083 frente
a capsula 0,051, divRMS ~4x el solver, solver de referencia
propio con error ~0,026, held-out de 8 configs, tiempos solo
en VM compartida, sin validar en el PC de Didac ni en Unity
real, sin textura 3D en Unity.

## 0.14.0 - Galileo 3D y ruta 3D validada (fase 3, 2026-12-21)
Autor: Didac. Propuesta de Didac (docs/referencias/IDEAS.md):
obstaculos moviles en el modo volumen y validacion de la ruta
3D contra el solver.

### Galileo 3D (volumen_obstaculos_ex)
Extension compatible: VolumenObstaculo no cambia; la nueva
VolumenObstaculoEx anade vx,vy,vz y volumen_obstaculos equivale
a velocidad cero (verificado identico en tests). En el marco
del obstaculo el flujo relativo es (1-vx,-vy,-vz); se rota ese
marco al eje +x que conoce la red fijando la referencia
vertical (eje y canonico = proyeccion de +y mundo, sin
ambiguedad de roll; si el flujo relativo es casi vertical se
usa +z y el suelo deja de ser exacto), escala por su modulo,
Re efectivo = Re*modulo recortado a 30..300, p escala con el
cuadrado, y se vuelve al laboratorio sumando V. Dentro del
solido el fluido se mueve con el obstaculo; bajo el suelo,
cero. Con velocidad horizontal el suelo y=-1 se conserva
exacto (rotacion sobre Y); con vy el suelo canonico inclinado
se aproxima por el plano y=-1. Correccion de capa de suelo
V*exp(-(y+1)/0,12) restada al campo (en el laboratorio el
suelo esta quieto y el campo canonico daria u=V en y=-1;
delta calibrado en las escenas de abajo). Varios obstaculos con
velocidades distintas: cada campo en su marco y mezcla SDF,
aproximado como la mezcla estatica. Banda de rejilla: estela
en la direccion del flujo relativo y sdf<0,35 si hay moviles.
Unity HexaTitanVolumen pasa la velocidad del Rigidbody
(cacheado en Start, cero asignaciones); puente fijar_escena_3d
acepta vx,vy,vz con |V|<=1 y la misma transformacion en numpy,
con incertidumbre RMSE u 0,182 declarada.

### Validacion contra solver (bench/validar_galileo3d.py)
Equivalente declarado: solver en el marco del obstaculo
(entrada (1,0,0)-V, suelo deslizante a -V, obstaculo fijo;
galileano exacto salvo contornos del dominio finito), campo
devuelto al laboratorio sumando V, rejilla 64x32x64, t=6,
RMSE en fluido sdf>0 por la API C. Controles estaticos de las
mismas configuraciones: capsula suspendida vec 0,125 (u 0,109),
caja suelo yaw0,25 vec 0,217 (u 0,199): son configuraciones
duras frente al held-out medio 0,065, asi que la comparacion
valida es Galileo contra sin Galileo en la misma escena.

| escena | Galileo vec/u | sin Galileo vec/u |
|---|---|---|
| capsula suspendida vz=0,5 | 0,188/0,130 | 0,264/0,220 |
| capsula suelo vz=0,4 | 0,163/0,122 | 0,215/0,181 |
| caja suelo vx=0,4 a favor | 0,271/0,213 | 0,310/0,277 |
| caja suelo vx=-0,4 en contra | 0,299/0,269 | 0,268/0,233 |
| capsula diagonal vx=vz=0,3 | 0,162/0,110 | 0,231/0,199 |
| caja suspendida vy=0,25 vertical | 0,272/0,249 | 0,234/0,202 |
| media 6 moviles | 0,226/0,182 | 0,254/0,219 |

Galileo mejora el campo en lateral, diagonal y a favor
(-11% vectorial medio, -17% en u) y la estela se desplaza en
la direccion correcta; negativos honestos: en contra del
flujo (vx=-0,4, flujo relativo 1,4) y en vertical (vy) empeora
frente al campo estatico. Ablaciones: no escalar Re empeora
(0,244); mezclar 0,7 Galileo + 0,3 estatico mejora a 0,218
pero diluye la fisica y calibra sobre 6 escenas: no se integra.

### Ruta 3D contra solver (agente_imagina/experimento3d.py)
24 escenas (18 estaticas 1-2 obstaculos, 6 con un obstaculo
movil horizontal |V| 0,25-0,4), solver 48x24x48, agente en el
campo del solver (moviles: campo en el marco del obstaculo
trasladado con el, aproximacion declarada), ruido sigma=0,01,
colision SDF exacta + suelo, 2 repeticiones (n=48; moviles
n=12, intervalos anchos). MPPI H=8 K=48 como el puente.

| agente | exito IC95 | colision | pasos | energia | ms/dec |
|---|---|---|---|---|---|
| reactivo | 0,69 [0,55,0,80] | 0,31 | 20 | 0,83 | 0,01 |
| A* 3D sin viento | 0,90 [0,78,0,95] | 0,10 | 25 | 1,02 | 11,9 |
| MPPI-HexaTitan | 1,00 [0,93,1,00] | 0,00 | 37 | 0,69 | 6,9 |
| MPPI-solver (cota) | 1,00 [0,93,1,00] | 0,00 | 35 | 0,68 | 3,4 |

MPPI-HexaTitan iguala a la cota con solver en exito y casi en
energia (0,69 frente a 0,68), con -32% de energia frente a A*
y cero colisiones frente a 0,10; cuesta mas pasos (37 frente
a 25). En moviles todos aciertan (escenas faciles, dmin medio
0,37: no discrimina). Imagen trayectorias3d.png en
docs/referencias/agente_imagina/.

### Verificacion y limites 0.14
Tests 46 CHECK (41 anteriores + 5 de Galileo: interior movil,
estela desplazada, flujo relativo a favor/en contra y campo
lejano, velocidad cero identica, mezcla dos moviles), paridad
SIMD/escalar como en 0.13, ASan/UBSan sin avisos, 64 simbolos
en libhexatitan.so (nuevo volumen_obstaculos_ex) con los 9 que
importa HexaTitanVolumen.cs verificados por nm -D. Limites:
Galileo peor en contra y en vertical, campo estacionario en el
marco del obstaculo sin historia ni desprendimiento, suelo
aproximado con vy, multi movil sin validar contra solver,
entrada uniforme, Re 30..300, multi estatico 0,158, tiempos
solo en VM, sin validar en PC ni Unity real.
