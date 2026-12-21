/* Inferencia int8 de HexaBrain v3 QAT (formato HXQ8).
   Autor: Didac (2026-12-21). Modulo aparte en chip/: no toca la
   API ni los pesos float del motor. Replica la aritmetica
   fake-quant de qat_int8.py: pesos int8 escala por canal de
   salida, activaciones int8 rangos fijos (entrada [-2,2],
   pre-tanh [-8,8], post-tanh [-1,1]), acumulador int32,
   sesgos float, tanh racional, Eco Top-1. */
#ifndef HEXA_INT8_H
#define HEXA_INT8_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define HXQ8_IN 13
#define HXQ8_H 64
#define HXQ8_E 6
#define HXQ8_R 16
typedef struct {
    int8_t gate_q[HXQ8_E][HXQ8_IN];
    float gate_esc[HXQ8_E], gate_b[HXQ8_E];
    int8_t fc1_q[HXQ8_E][HXQ8_IN][HXQ8_H]; /* transpuesto al cargar */
    float fc1_esc[HXQ8_E][HXQ8_H], fc1_b[HXQ8_E][HXQ8_H];
    int8_t a2_q[HXQ8_E][HXQ8_H][HXQ8_R]; /* transpuesto */
    float a2_esc[HXQ8_E][HXQ8_R];
    int8_t b2_q[HXQ8_E][HXQ8_R][HXQ8_H]; /* transpuesto */
    float b2_esc[HXQ8_E][HXQ8_H], b2_b[HXQ8_E][HXQ8_H];
    int8_t fc3_q[HXQ8_E][3][HXQ8_H];
    float fc3_esc[HXQ8_E][3], fc3_b[HXQ8_E][3];
} HexaInt8;
/* 0 si carga bien. */
int hexa_int8_cargar(HexaInt8* m, const char* ruta);
/* Eco Top-1: entradas [n][13] ya construidas como las de la red
   v3, salidas [n][3] (vx, vy, p). */
void hexa_int8_eco(const HexaInt8* m, const float* entradas,
                   float* salidas, int n);
#ifdef __cplusplus
}
#endif
#endif
