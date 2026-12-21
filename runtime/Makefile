# Runtime unificado int8 multiagente. Autor: Didac (2026-12-21).
# Dependencia: ../chip/hexa_int8.{h,c} y pesos HXQ8 de ../weights/.
CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra -std=c11
OMP ?= -fopenmp
SRC = hexatitan_runtime.c ../chip/hexa_int8.c

all: libhexatitan_runtime.so test_runtime bench_runtime

libhexatitan_runtime.so: $(SRC) hexatitan_runtime.h ../chip/hexa_int8.h
	$(CC) $(CFLAGS) $(OMP) -fPIC -shared $(SRC) -o $@ -lm

test_runtime: test_runtime.c $(SRC) hexatitan_runtime.h
	$(CC) $(CFLAGS) $(OMP) test_runtime.c $(SRC) -o $@ -lm

bench_runtime: bench_runtime.c $(SRC) hexatitan_runtime.h
	$(CC) $(CFLAGS) $(OMP) bench_runtime.c $(SRC) -o $@ -lm

test: test_runtime
	./test_runtime

asan: test_runtime.c $(SRC) hexatitan_runtime.h
	$(CC) -O1 -g -Wall -Wextra -std=c11 -fsanitize=address,undefined \
	    test_runtime.c $(SRC) -o test_runtime_asan -lm
	ASAN_OPTIONS=detect_leaks=0 ./test_runtime_asan

clean:
	rm -f libhexatitan_runtime.so test_runtime bench_runtime test_runtime_asan

# Kernel int8 vectorizado: sin -march=native fijar escena cuesta
# ~15 ms; con native ~3,5 ms (1 hilo, VM). Ver RESULTADOS_RUNTIME.md.
native:
	$(MAKE) clean
	$(MAKE) CFLAGS="-O3 -march=native -Wall -Wextra -std=c11"
