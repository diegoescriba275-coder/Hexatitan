#ifndef HEXA_BRAIN_H
#define HEXA_BRAIN_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
#if defined(_MSC_VER)
#define HEXA_ALIGN16 __declspec(align(16))
#else
#define HEXA_ALIGN16 __attribute__((aligned(16)))
#endif
#define HEXA_NUM_EXPERTS 6
#define HEXA_INPUT_DIM 7      /* formato historico (solo circulos) */
#define HEXA_INPUT_DIM_V2 11  /* 0.10: + tipo, ax, ay, angulo */
#define HEXA_INPUT_DIM_V3 13  /* 0.11: + lx, ly locales al obstaculo */
#define HEXA_INPUT_MAX 13
#define HEXA_HIDDEN_DIM 64
#define HEXA_OUTPUT_DIM 3
#define HEXA_TOTAL_FLOATS 29250 /* corregido: 29244 omitia gate_b */
typedef enum { HEXA_MODE_ECO = 0, HEXA_MODE_FULL = 1 } HexaMode;
typedef struct { float cx, cy, radius; } HexaCircleObstacle;
typedef struct {
    HEXA_ALIGN16 float gate_w[HEXA_INPUT_MAX * HEXA_NUM_EXPERTS];
    HEXA_ALIGN16 float gate_b[HEXA_NUM_EXPERTS];
    HEXA_ALIGN16 float w1[HEXA_NUM_EXPERTS][HEXA_INPUT_MAX * HEXA_HIDDEN_DIM];
    HEXA_ALIGN16 float b1[HEXA_NUM_EXPERTS][HEXA_HIDDEN_DIM];
    HEXA_ALIGN16 float w2[HEXA_NUM_EXPERTS][HEXA_HIDDEN_DIM * HEXA_HIDDEN_DIM];
    HEXA_ALIGN16 float b2[HEXA_NUM_EXPERTS][HEXA_HIDDEN_DIM];
    HEXA_ALIGN16 float w3[HEXA_NUM_EXPERTS][HEXA_HIDDEN_DIM * HEXA_OUTPUT_DIM];
    HEXA_ALIGN16 float b3[HEXA_NUM_EXPERTS][HEXA_OUTPUT_DIM];
    /* Bajo rango (0.9): si rank>0, fc1/fc2 se evaluan factorizadas
       W ~= A*B con A[entrada][rango] y B[rango][salida] por experto.
       rank1=0 => fc1 densa en w1. rank2=0 => fc2 densa en w2. */
    int rank1, rank2;
    int input_dim; /* 7 historico, 11 en 0.10, 13 en 0.11 (HXLR v2/v3) */
    float* lr_a1; /* [experto][input_dim][rank1] */
    float* lr_b1; /* [experto][rank1][64]  */
    float* lr_a2; /* [experto][64][rank2]  */
    float* lr_b2; /* [experto][rank2][64]  */
    int is_loaded_from_disk;
} HexaBrainModel;
HexaBrainModel* hexa_brain_create(void);
void hexa_brain_destroy(HexaBrainModel* model);
int hexa_brain_load(HexaBrainModel* model, const char* weights_path);
void hexa_brain_infer_batch_7d(const HexaBrainModel* model,
    const float* x, const float* y, const float* sdf_norm,
    const float* nx, const float* ny, float t, float re, HexaMode mode,
    float* out_vx, float* out_vy, float* out_p, int count);
/* Inferencia v2/v3: entradas extra por punto del obstaculo mas
   cercano: tipo (0 circulo, 1 rectangulo), semianchos ax/ay (circulo:
   ax=ay=radio), angulo del rectangulo respecto al flujo y, en v3
   (0.11), coordenadas locales lx/ly del punto en el marco del
   obstaculo (relativas a su centro, giradas -angulo; la red las
   recibe escaladas x0,5). Con un modelo de menos entradas se ignoran
   las sobrantes. Arrays NULL = circulo por defecto (tipo 0,
   ax=ay=0.2, angulo 0, lx=ly=0). */
void hexa_brain_infer_batch_ex(const HexaBrainModel* model,
    const float* x, const float* y, const float* sdf_norm,
    const float* nx, const float* ny,
    const float* tipo, const float* ax, const float* ay,
    const float* angulo, const float* lx, const float* ly,
    float t, float re, HexaMode mode,
    float* out_vx, float* out_vy, float* out_p, int count);
void hexa_brain_step_particles_7d(const HexaBrainModel* model,
    float* px, float* py, float* vx, float* vy, float* out_p, int count,
    float dt, float t, float re, HexaMode mode,
    const HexaCircleObstacle* obstacles, int obs_count,
    float min_clearance, float restitution);
#ifdef __cplusplus
}
#endif
#endif
