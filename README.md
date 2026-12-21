# HexaTitan

![HexaTitan: el agente MPPI imagina futuros con el campo de fluidos y llega; A* con mapa inicial choca. 20 escenas dinámicas × 2: A* éxito 0,72 y colisión 0,28; MPPI-HexaTitan éxito 1,00 y colisión 0,00](media/portada.svg)

**Autor: Diego Escriba Vizcarro** (2026-12-21). Motor de fluidos 2D/2.5D/3D para
juegos y agentes en CPU, sin GPU: una red pequeña de expertos
(HexaBrain) evalúa el campo de velocidad alrededor de obstáculos,
un transporte estilo TITAN mueve el humo, y encima un runtime
multiagente imagina futuros (MPPI) antes de actuar. Todo medido
contra un solver propio, con held-out, tests ciegos y negativos
documentados.

> Licencia Apache-2.0, elegida por Diego Escriba Vizcarro el
> 2026-12-21; ver `LICENSE` y `NOTICE`.

## Qué hay

| pieza | carpeta | qué hace |
|---|---|---|
| Motor 0.14 | `include/`, `src/`, `weights/` | API C: fluido 2D, mundo por parches, capas 2.5D, volumen 3D (esfera/caja/cápsula, yaw/pitch/roll, Galileo) |
| Unity | `unity/` | Componentes C# 2D, mundo y volumen, cero asignaciones por fotograma. **No verificado en editor real** |
| Runtime int8 | `runtime/`, `chip/` | Campo QAT int8 compartido + N agentes MPPI en paralelo con identidad/cautela opcionales |
| Puente LLM/MCP | `puente_llm/` | 12 herramientas para que una IA consulte la física con incertidumbre declarada |
| Agente | `agente/`, `media/` | MPPI en C y vídeo demo de 17 s |
| Resultados | `docs/`, PDFs | Tablas medidas, límites y negativos |

## Números clave (VM compartida, confirmar en PC dedicado)

- 3D contra 2.5D: RMSE u 0,059 frente a 0,330 en test ciego.
- Agente que imagina en dinámico: éxito 1,00, colisiones 0,00
  frente a A* 0,72/0,28; ruta 3D contra solver iguala la cota
  con solver (1,00/0,00, energía 0,69 frente a A* 1,02).
- Runtime: 64 agentes deciden en 1,4–1,8 ms a 4 hilos;
  fijar escena (campo int8 64×64) 3,5 ms a 1 hilo, 1,1 ms a 4.
- Familia int8 completa (2D+3D+HexaQuantum): ~53 KiB de pesos,
  error a +0–3 % del float.

## Límites honestos

Campo estacionario por escena, entrada uniforme sin capa
límite, multi-obstáculo 3D con error ~2,5× el de uno solo,
divergencia lejos del solver, Galileo peor en contra/vertical,
tiempos solo en VM compartida, sin validar en PC dedicado ni en
Unity real. Detalle en `docs/RESULTADOS.md`.

## Empezar

Ver `INSTALACION.md`. Primero restaura los binarios (pesos, PDF,
imágenes y vídeo viajan en base64):
`python3 herramientas/restaurar_binarios.py`. Después:
`make test && make lib`, y en
`runtime/`: `make native && ./test_runtime`.

## Licencia

Copyright 2026 Diego Escriba Vizcarro. HexaTitan se distribuye bajo la licencia
Apache-2.0; ver `LICENSE` y `NOTICE`.
