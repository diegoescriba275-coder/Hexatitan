# Instalación y compilación

Autor: Diego Escriba Vizcarro (2026-12-21). Probado en Linux x86-64 con gcc y
OpenMP (VM compartida). Windows/macOS: sin probar todavía.

## Binarios

Pesos, PDF, imágenes y vídeo se distribuyen codificados en
base64 (`.b64`) con manifiesto SHA256. Restáuralos una vez:

```bash
python3 herramientas/restaurar_binarios.py
```

El script verifica la huella de cada archivo antes de escribirlo.

## Motor

```bash
make test        # 46 CHECK del motor 0.14
make lib         # libhexatitan.so
make demo_volumen_bin && ./demo_volumen_bin
```

Pesos: `weights/hexa_weights_7d.bin` (2D v3) y
`weights/hexa_weights_3d.bin` (volumen fase 2). API en
`include/fluido.h`, `mundo.h`, `capas.h`, `volumen.h`.

## Runtime int8 multiagente

```bash
cd runtime
make native      # -O3 -march=native: kernel int8 vectorizado
./test_runtime   # 18 CHECK
OMP_NUM_THREADS=4 ./bench_runtime
```

Sin `-march=native` (`make` a secas, portable) fijar escena
cuesta ~15 ms en vez de ~3,5 ms a 1 hilo: la ganancia depende
de que el compilador vectorice el axpy int32. Pesos int8:
`weights/hexa_qat_int8_hxq8.bin` (18,8 KiB).

## Puente LLM/MCP

```bash
cd puente_llm
python3 servidor_mcp.py   # MCP por stdio, sin dependencias
python3 test_puente.py
```

Necesita `libhexatitan.so` compilada en la raíz y numpy.

## Unity

Ver `unity/ejemplo/README_EJEMPLO.md`. Resumen: compila
`libhexatitan` para tu plataforma, ponla en `Assets/Plugins`,
copia los `.cs` de `unity/` y los pesos junto al ejecutable o
ajusta `rutaPesos`. **No verificado en editor Unity real**:
símbolos comprobados con `nm -D`, escena pendiente de probar
en el PC del autor.
