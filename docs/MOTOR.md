# Motor de fluidos HexaTitan para juegos (0.13.0)
Autor: Didac.
API en include/fluido.h (parche), include/mundo.h (mundo abierto
por parches con presupuesto y LOD) e include/capas.h (2.5D por
capas). HexaBrain Eco (red v3 de 13 entradas, fc2 bajo rango)
evalua el campo de velocidad alrededor de obstaculos circulares
y rectangulares moviles (Galileo+rotacion, mezcla ponderada por
SDF con varios obstaculos); el stencil ternario estilo TITAN
transporta humo con difusion que escala con dt y rejilla y
emision calibrada por rejilla. Emision por llamada o por segundo
(fluido_emitir_por_segundo). Sin asignaciones por fotograma en el
paso estacionario; activar un parche de mundo asigna y lee pesos.
Plugin Unity: unity/HexaTitan.cs (un parche, mapeo mundo->[-1,1]
con centroParche/tamParche) y unity/HexaTitanMundo.cs (mundo).
Solo bloquean el humo los obstaculos asignados al componente;
los colliders no asignados no cuentan como solido.
Medido y limitaciones: README.md y docs/RESULTADOS.md (held-out,
test ciego 0.12, convergencia del solver, negativos).

Modo volumen 3D (0.13): include/volumen.h, HexaBrain3D fase 2
(esfera/caja/capsula con yaw/pitch/roll, mezcla multi-obstaculo
por SDF tau=0,25/umbral 0,35) con campo en banda estrecha
cacheado y transporte de humo en voxeles; consultas exactas por
punto/lote y cortes RGBA. Inferencia AVX2+FMA con despacho en
tiempo de ejecucion y respaldo SSE2/escalar. Plugin
unity/HexaTitanVolumen.cs (corte en textura, sin textura 3D;
no verificado en editor real). Galileo 3D en 0.14
(volumen_obstaculos_ex, marco del flujo relativo con
vertical fijada); sin capa limite atmosferica;
metricas y limites en docs/RESULTADOS.md seccion 0.13.0.
