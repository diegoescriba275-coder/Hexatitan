# HexaBrain en silicio: simulacion del nucleo (Didac, 2026-12-21)

Modelo de ciclos + cuantizacion con pesos reales + Verilog del nucleo.
**No es medicion en FPGA**: en la VM no hay iverilog/verilator/yosys
(apt sin el paquete, pyverilog necesita iverilog), asi que el Verilog
queda escrito y sin sintetizar aqui, declarado.

## Nucleo
Red v3 13->64->(fc2 rango 16)->64->3, 6 expertos Top-1, tanh racional.
19.302 parametros, 77.232 B en float. **3.150 MACs/punto** Top-1
(gate 78 + fc1 832 + bajo rango 2.048 + fc3 192).
SRAM de pesos: int8 18,8 KiB, pesos12 28,3 KiB, int16 37,7 KiB,
float 75,4 KiB. Todo cabe en SRAM on-chip de una FPGA modesta.

## Cuantizacion contra float (20.000 entradas realistas, pesos reales)
| formato | RMSE u | sin flip router | p99 | acuerdo router |
|---|---:|---:|---:|---:|
| int8/int8 | 0,064 | 0,039 | 0,108 | 99,75 % |
| pesos8/act16 | 0,042 | 0,016 | 0,043 | 99,84 % |
| pesos12/act16 | 0,018 | 0,0013 | 0,0029 | 99,99 % |
| int16/int16 | 0,0057 | 0,00015 | 0,00042 | 99,995 % |

Lectura: int16 es practicamente gratis en error (el RMSE global lo
dominan 1-2 flips de router en 20.000). int8 post-entreno degrada de
verdad (0,039 sin flips, comparable al error del propio campo 0,049):
necesitaria QAT. El punto dulce sin reentrenar es pesos12/act16.
Los flips de router son el riesgo oculto: cambian de experto y el
error salta a ~1-2 en esos puntos raros.

## Ciclos y throughput (modelo, overhead 40 ciclos declarado)
| MACs paralelos | ciclos/punto | Mpuntos/s 100 MHz | Mpuntos/s 200 MHz | ns/punto 200 MHz |
|---:|---:|---:|---:|---:|
| 16 | 237 | 0,42 | 0,84 | 1.185 |
| 64 | 90 | 1,11 | 2,22 | 450 |
| 256 | 53 | 1,89 | 3,77 | 265 |

CPU AVX2 de referencia: ~445-836 ns/punto segun version/sesion VM.
Un datapath de 64 MACs a 200 MHz ya lo iguala o bate en latencia por
punto, y con pipeline entre puntos el throughput sube mas (no modelado:
el modelo es latencia serie, conservador). Area: 64 MACs int16 +
37,7 KiB SRAM es un bloque pequeno en FPGA (orden de pocos % de una
Artix-7 mediana; estimacion, no sintesis).

## Energia estimada (orden de magnitud, supuestos declarados)
MAC int8 0,3 pJ, int16 1,0 pJ, float32 4,6 pJ (45 nm tipo Horowitz),
lectura SRAM 0,5 pJ/byte de peso usado:
int8 2,5 nJ/punto, int16 6,3 nJ, float32 20,8 nJ.
CPU: 600 ns a ~5 W de nucleo = ~3 uJ/punto. Ratio estimado ~500x
(int16) a ~1.200x (int8) en energia por punto. Es estimacion de
orden de magnitud, no medicion: el numero real exige FPGA y vatimetro.

## Veredicto
El nucleo encaja en silicio tal como se diseno: pesos en SRAM, MACs
regulares, tanh sin divisiones caras (LUT en implementacion real),
determinista. int16 sin reentrenar ya funciona; int8 pide QAT.
Siguiente paso real: sintetizar hexa_core.v en una FPGA barata y
medir frecuencia, area y energia de verdad. El ASIC solo con volumen.

Archivos: hexa_core.v, modelo_chip.py, resultados_chip.json,
chip_figura.png, HexaBrain_chip.pdf. Motor sin tocar, nada publicado.

## QAT int8 (2026-12-21, Didac)
Ajuste fino desde pesos 0.12 con fake-quant int8: pesos escala
simetrica por canal de salida, activaciones int8 rangos fijos
(entrada [-2,2], pre-tanh [-8,8], post-tanh [-1,1]), STE, sesgos
float (acumulador int32), tanh racional. 2.000 epocas, lr 3e-4,
misma mezcla/perdida de datos 0.12 sin terminos div/vort (declarado);
control = mismo ajuste fino sin cuantizar, misma semilla.
Protocolo held-out en Python rejilla 64 (float 0.12 da
0,0507/0,0911/0,1591 frente a 0,0493/0,0892/0,1576 en C; diferencia
de protocolo declarada). Test ciego no tocado.

RMSE u held-out circulos/rectangulos/bloques:
| variante | circ | rect | bloques |
|---|---:|---:|---:|
| float 0.12 | 0,0507 | 0,0911 | 0,1591 |
| int8 post-entreno (por canal) | 0,0825 | 0,1133 | 0,1726 |
| **QAT int8** | **0,0509** | **0,0901** | **0,1505** |
| control float ajuste fino | 0,0418 | 0,0838 | 0,1403 |
| control int8 post | 0,0925 | 0,1224 | 0,1603 |

Veredicto: QAT recupera el nivel float 0.12 en int8 completo
(circulos igual, rectangulos y bloques incluso mejores que 0.12),
frente a la degradacion clara del int8 post-entreno. El coste de
8 bits se ve contra el control float del mismo ajuste fino:
+22 %/+8 %/+7 % RMSE. Variante lr 1e-4 (1.500 ep) peor:
0,0538/0,0939/0,1573. Error de cuantizacion QAT int8 contra su
propio float en entradas realistas: RMSE u 0,076 (0,049 sin flip),
acuerdo router 99,70 %; la red cuantizada ya no aproxima a su
version float, aproxima los datos. Pesos variante aparte:
hexa_qat_int8.pt/.bin; originales intactos. Codigo qat_int8.py,
resultados_qat.json, qat_figura.png, HexaBrain_chip_QAT.pdf.

## Familia completa en int8 (2026-12-21, Didac)
QAT int8 aplicado a la red 3D fase 2 y a la red V_eff de
HexaQuantum con el mismo metodo (fake-quant por canal, STE,
control float mismo ajuste fino), mas inferencia int8 en C de
la red 2D. Ciegos no tocados; originales intactos (md5
verificados antes/despues). Codigo qat_familia.py,
resultados_qat_familia.json, qat_familia_figura.png,
HexaBrain_chip_familia_QAT.pdf.

| red | parametros | KiB int8* | RMSE float | RMSE int8 post | RMSE QAT int8 | control float |
|---|---:|---:|---:|---:|---:|---:|
| 2D v3 circ/rect/bloq | 19.302 | 18,8 | 0,0507/0,0911/0,1591 | 0,0825/0,1133/0,1726 | **0,0509/0,0901/0,1505** | 0,0418/0,0838/0,1403 |
| 3D f2 held-out/regresion f1 | 29.896 | 29,2 | 0,0646/0,0540 | 0,0723/0,0622 | **0,0663/0,0596** | 0,0619/0,0536 |
| Quantum V_eff | 4.993 | 4,9 | 0,3462 | 0,3574 | **0,3523** | 0,3420 |

* Pesos int8 (1 byte/parametro); sesgos/escalas float32 aparte
en los archivos variante (red3d_qat_int8.npz 37.156 B,
veff_qat_int8.npz 8.630 B, hexa_qat_int8_hxq8.bin 25.254 B).

Lectura honesta: la 2D recupera el nivel float; la 3D recupera
la mayor parte (+2,6 % held-out f2, +10 % regresion f1 sobre el
float; coste 8 bits contra control +7 %/+11 %) y la cuantica
recuperacion parcial (+1,8 % sobre float, mediana por config
0,312 frente a 0,305). Ajuste fino 3D sin div/vort (declarado);
1.500 epocas 3D, 2.000 cuantica, lr 3e-4.

Inferencia int8 en C (hexa_int8.c/.h, formato HXQ8 variante,
sin tocar API/pesos float): paridad contra QAT Python en 20.000
entradas realistas RMSE u 1,07e-04, max 0,0148. Bench Eco
1 hilo VM compartida, medianas entrelazadas, mismos pesos QAT:
int8 480-485 ns/punto, float del motor 535-538 ns/punto
(1,11x). La primera version escalar era 1.558 ns/punto (2,9x
mas lenta que float); pesos transpuestos tipo axpy con
acumulacion int32 vectorizada lo arreglaron. En CPU la ganancia
es modesta; en silicio manda la energia estimada.
