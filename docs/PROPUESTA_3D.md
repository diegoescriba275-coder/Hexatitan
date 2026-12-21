# Propuesta HexaBrain 3D (idea de Didac, 2026-12-21)

Autor: Didac. Revisión de Muse el mismo día. Estado: propuesta, no implementada.

## Idea

Extender HexaBrain v3 2D (13 entradas) a 3D real con vector de 18 entradas: x,y,z, sin(2t), Re normalizado, SDF, normal 3D, tipo de primitiva (esfera/caja/cápsula), semianchos ax,ay,az, yaw y pitch efectivos respecto al flujo relativo, y coordenadas locales lx,ly,lz. Salidas vx,vy,vz,p. Suelo en y=-1 para que la red aprenda capa límite y vórtice en herradura sin entradas extra.

Arquitectura propuesta: 18→96→96→4, 8 expertos Top-1, fc2 bajo rango 16, ~165 KiB de pesos.

Dataset propuesto: solver GPU (Taichi/PyTorch CUDA) 96×64×96, ~120 configuraciones en tres bloques (apoyados en suelo, suspendidos, bloques grandes girados dirigidos) + 16 held-out por distancia normalizada. Simetría especular en Z. Pérdida MSE ponderada en estela y banda SDF + divergencia 3D λ=0,1.

## Revisión de Muse

Lo que está bien: coordenadas locales (lección de la v3), dataset dirigido desde el inicio (lección de la 0.10), held-out por distancia, simetría especular, suelo como parte del dominio, bajo rango y Top-1.

Correcciones necesarias:

1. **El coste no está en los pesos, está en los vóxeles.** 18→96→96→4 con bajo rango 16 son ~5.200 MAC/punto frente a ~3.100 de la v3: +69 % por punto, no "apenas sube". Y un parche 48³ tiene 110.592 vóxeles frente a 2.304 de 48²: 48× más puntos. A ~500-800 ns/punto son decenas de ms por parche en 1 hilo. Sin banda estrecha (evaluar solo cerca del obstáculo, la estela y los emisores; campo lejano analítico) o rejilla gruesa con sobremuestreo, no entra en CPU. Los buffers de un parche 48³ (u,v,w,p,humo×2) son ~2,7 MB: el conjunto caliente ya no es el de 2D.
2. **Falta el tercer ángulo (roll)** para caja/cápsula general; yaw+pitch no describen toda orientación. Las coordenadas locales ayudan pero no lo sustituyen en general.
3. **Tipo ordinal 0/1/2 es mala codificación**: impone un orden y distancias falsas entre primitivas. Mejor one-hot o dos bits. Cápsula y cilindro no son la misma SDF; no agruparlos.
4. **El suelo es un segundo obstáculo permanente** y la red ve el más cercano: cerca del suelo y del edificio a la vez es justo el problema multi-obstáculo. La mezcla ponderada por SDF de la 0.12 ayuda, pero hay que entrenar con suelo presente siempre, no como caso especial.
5. **sin(2t) solo**: si el dataset es estacionario, sobra; si es transitorio con desprendimiento, falta fase completa (sin+cos) y la frecuencia depende de Re y forma (Strouhal). Decidir antes de generar datos.
6. **Perfil de entrada**: edificios reales ven capa límite atmosférica, no flujo uniforme. Sin un parámetro de perfil, la red aprende solo viento uniforme.
7. **Divergencia**: usar derivada total a través de las entradas (lección de la 0.12: la parcial no penalizaba la real) y recalibrar λ; añadir penalización de vorticidad en estela como en la 0.12.
8. **120 configuraciones en un espacio de parámetros mucho mayor** (posición 3, tamaño 3, ángulos 2-3, Re, tipo) es disperso. Empezar acotado: esfera + caja en suelo, solo yaw, y expandir por fases midiendo held-out en cada una.
9. **No hay GPU en esta VM** (sin nvidia-smi, torch del sistema ausente; 4 núcleos). El solver 96×64×96 en CPU con Poisson por paso no genera 120 configuraciones en tiempo razonable aquí. Opciones: solver CPU más pequeño (64×32×64) con multigrid, o generar datos en el PC de Didac si tiene GPU, o servicio GPU externo con su aprobación.
10. **Línea base obligatoria**: comparar contra el 2.5D por capas actual en las mismas escenas. El 3D solo merece la pena si bate al 2.5D en error por milisegundo.

## Camino recomendado por fases

- Fase 0: benchmark de inferencia 3D en C con pesos aleatorios (rejillas 24³, 32³, 48×16×48, banda estrecha) para fijar el presupuesto antes de generar datos.
- Fase 1: solver 3D acotado + dataset esfera/caja en suelo, solo yaw, held-out y test ciego; entrenar 64 y 96 de ancho y comparar; comparar contra 2.5D.
- Fase 2: pitch/roll, cápsula, suspendidos y bloques grandes dirigidos, solo si la fase 1 bate al 2.5D.

## Resultado del prototipo acotado (2026-12-21)

Autor: Didac. Fase 0 y fase 1 ejecutadas en `hexatitan3d/`
(prototipo separado, 0.12 intacta). Veredicto de puerta:
**pasa**. Held-out RMSE u 3D 0,059 frente a 2.5D 0,325;
test ciego 0,059 frente a 0,330; coste comparable
(24³ banda 2,39+0,06 ms frente a 2.91 ms del 2.5D de
4 capas, 1 hilo AVX2 en VM). Detalle, limitaciones y
archivos en `hexatitan3d/RESULTADOS3D.md`. Fase 2
(pitch/roll, cápsula, multi-obstáculo, integración en
motor/Unity) solo si Didac lo decide.

## Fase 2 ejecutada (2026-12-21)

Pitch/roll reales, cápsula con SDF exacta codificada (0,0) en
el one-hot (sin cambio de formato HX3D), dataset 36+8+8 con
ciego nuevo y mezcla anti-olvido con fase 1, y
multi-obstáculo con mezcla ponderada por SDF calibrada contra
solver (τ=0,25). Held-out/ciego RMSE u 0,065/0,062; cápsula
0,051, caja pitch/roll 0,084 (tipo débil), regresión fase 1
0,054 sin olvido; multi 0,179→0,158 (−12 %, divRMS −61 %) con
coste +42 % con umbral 0,35 en banda estrecha. Detalle en
`hexatitan3d/RESULTADOS3D.md`. Autor: Didac.

## Integracion en el motor (0.13.0, 2026-12-21)
Elegida por Didac: el prototipo pasa a modo volumen del mismo
HexaTitan (include/volumen.h, src/volumen.c,
unity/HexaTitanVolumen.cs, pesos weights/hexa_weights_3d.bin).
Regresion desde la API integrada: held-out fase 2 RMSE u 0,0652
(torch 0,0646, diferencia por tanh racional), multi 0,1574.
Limites y coste en docs/RESULTADOS.md seccion 0.13.0. Nada
publicado; autoria de Didac.
