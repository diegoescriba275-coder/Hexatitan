CC=gcc
CFLAGS=-O3 -msse2 -fopenmp -ffast-math -Wall -Wextra -Iinclude
SRC=src/hexa_brain.c src/fluido.c src/mundo.c src/capas.c src/volumen.c
all: demo_bin test
demo_bin: $(SRC) demo/demo_juego.c
	$(CC) $(CFLAGS) $(SRC) demo/demo_juego.c -o demo_juego_bin -lm
test: $(SRC) tests/test_motor.c
	$(CC) -O2 -msse2 -fopenmp -Wall -Wextra -Iinclude $(SRC) tests/test_motor.c -o tests/test_motor -lm
	OMP_NUM_THREADS=1 ./tests/test_motor
lib: $(SRC)
	$(CC) $(CFLAGS) -fPIC -shared $(SRC) -o libhexatitan.so -lm
demo_rect_bin: $(SRC) demo/demo_rect.c
	$(CC) $(CFLAGS) $(SRC) demo/demo_rect.c -o demo_rect_bin -lm
demo_volumen_bin: $(SRC) demo/demo_volumen.c
	$(CC) $(CFLAGS) $(SRC) demo/demo_volumen.c -o demo_volumen_bin -lm
bench_pc: $(SRC) bench/bench_pc.c
	$(CC) $(CFLAGS) $(SRC) bench/bench_pc.c -o bench/bench_pc -lm
bench_volumen: $(SRC) bench/bench_volumen.c
	$(CC) $(CFLAGS) $(SRC) bench/bench_volumen.c -o bench/bench_volumen -lm
