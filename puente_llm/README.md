# Puente HexaTitan <-> LLM

Autor de la idea: **Didac** (2026-12-21). El cerebro físico de
HexaTitan 0.12 (campo de velocidad + transporte de humo) y el
planificador del agente que imagina, expuestos como herramientas que
una IA conversacional invoca ante preguntas del mundo real en vez de
responder física de memoria.

## Piezas

- `hexatitan_tool.py` — instancia persistente segura entre hilos
  (lock; el motor C no es reentrante por instancia), validación con
  límites claros y despachador `ejecutar(nombre, argumentos)` que
  nunca lanza: devuelve JSON o `{"error": ...}`.
- `tools.json` — esquemas de herramienta en formato tool-calling
  (nombre, descripción de cuándo usarla, JSON Schema) y prompt de
  sistema que enseña a consultar antes de afirmar y a citar los
  números sin inventar.
- `demo_conversacional.py` — batería local de 28 preguntas en español
  sin API externa: un despachador simple elige herramienta, la
  ejecuta y compone la respuesta solo con números medidos. Incluye preguntas fuera de alcance que se rechazan declarando el límite.
- `test_puente.py` — 18 tests (campo, humo, rutas, seguridad, decision, 3D,
  errores de entrada, concurrencia con 8 hilos, esquemas).
- `RESULTADOS_PUENTE.md` — tabla de la batería, tiempos y límites.

## Herramientas

| herramienta | qué responde |
|---|---|
| `fijar_escena` | obstáculos círculo/rectángulo girado (con velocidad) + Reynolds [20, 400] |
| `consultar_campo` | viento y distancia exacta a obstáculos en un lote de puntos |
| `simular_humo` | masa, centro de masa, alcance, pico y concentración en sondas |
| `planificar_ruta` | ruta de dron con arrastre: MPPI (`rapido`) o híbrido A*+MPPI (`economico`) |
| `evaluar_seguridad` | veredicto de un punto o ruta con margen para el error de campo |
| `comparar_escenarios` | decision: base + hasta 8 variantes en una metrica, tabla con diferencias |
| `optimizar` | decision: mejor valor de un parametro (angulo, barrera, emisor) con busqueda gruesa + refinado; optimo de la busqueda, no global |
| `zona_segura` | decision: tiempo de llegada del humo a una rejilla de sondas y puntos limpios tras T s, umbral declarado |
| `fijar_escena_3d` | 3D: esfera/caja/capsula con yaw/pitch/roll y velocidad (Galileo 3D), suelo y=-1, Reynolds [30, 300] |
| `consultar_campo_3d` | viento 3D (vx,vy,vz), presion relativa y SDF exacta; flujo sobre el tejado |
| `simular_humo_3d` | humo en voxeles 32x16x32: masa, centro, alcance, sondas (prototipo) |
| `planificar_ruta_3d` | ruta de dron 3D con MPPI imaginando el campo 3D |

Dominio 2D [-1,1]×[-1,1] y 3D [-1,1]^3 con suelo y=-1, flujo de
entrada u=1. Toda respuesta trae `ms` e `incertidumbre`: 2D RMSE
0,099/0,255/0,362 con 1/2/3 obstáculos; 3D RMSE u 0,062 general,
0,051 cápsula, 0,083 caja pitch/roll, 0,158 multi (prototipo fase
2, un obstáculo entrenado y multi por mezcla, sin Galileo 3D,
presión relativa). Inferencia 3D en numpy desde el .bin HX3D, sin
torch (~3,7 µs/punto en lote).

## Conectarlo a un LLM real (tool-calling)

Sin claves en este repo: el bucle es el estándar de cualquier API con
herramientas. Pseudocódigo:

```python
import json
from hexatitan_tool import HexaTitanTool

datos = json.load(open('tools.json'))
tool = HexaTitanTool()
mensajes = [{'role': 'system', 'content': datos['prompt_sistema']},
            {'role': 'user', 'content': pregunta_del_usuario}]

while True:
    resp = cliente_llm(mensajes, tools=datos['tools'])  # tu proveedor
    if not resp.tool_calls:
        print(resp.content)          # respuesta final con los numeros
        break
    for llamada in resp.tool_calls:
        resultado = tool.ejecutar(llamada.name,
                                  json.loads(llamada.arguments))
        mensajes.append({'role': 'tool', 'name': llamada.name,
                         'content': json.dumps(resultado)})
```

La clave está en el prompt de sistema de `tools.json`: consultar
antes de afirmar física, citar los números tal cual con su
incertidumbre y declarar el límite cuando la pregunta sale del
alcance (química, Reynolds fuera de rango, presión absoluta/temperatura, obstáculos 3D móviles).

## Ejecutar

```bash
python3 demo_conversacional.py   # bateria de 28 preguntas
python3 servidor_mcp.py          # servidor MCP por stdio (12 herramientas)
python3 -m unittest test_puente  # tests
python3 hexatitan_tool.py        # ejemplo minimo
```

Requiere `../../libhexatitan.so` (compilar con `make lib` en la raíz
de hexatitan/), los pesos 0.12 y `../../../hexatitan3d/red3d_f2_s0.bin`
para el 3D. Nada publicado.
