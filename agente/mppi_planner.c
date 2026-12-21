/* MPPI en C contra libhexatitan real.
 * Autor: Didac (2026-12-21). Nada publicado.
 *
 * Replica la clase MPPI y coste_rollout de experimento3.py (K=64,
 * H=8, sigma_a=0,35, temp=0,05, lam_paso=0,01, lam_tiempo=0,05).
 * El RNG gaussiano es propio (splitmix64 + Box-Muller); su secuencia
 * difiere de la de numpy, asi que los resultados no seran identicos
 * a los de Python aunque algoritmo y coste sean los mismos.
 *
 * Bench en C puro (sin ctypes), escena tipo de ai_planner.c:
 *   gcc -O2 -Wall -Wextra -DMPPI_BENCH_MAIN mppi_planner.c \
 *       -o mppi_bench -L../../.. -lhexatitan -lm \
 *       -Wl,-rpath,'$ORIGIN/../../..'
 *   ./mppi_bench [pesos]
 * El bench tambien comprueba determinismo con la misma semilla y
 * que |a| <= VMAX en cada decision de la comprobacion.
 */
#define _POSIX_C_SOURCE 199309L
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mppi_planner.h"

#define DT 0.05
#define VMAX 0.9
#define DRAG 0.6
#define R_AG 0.03
#define SIGMA_A 0.35
#define TEMP 0.05
#define LAM_PASO 0.01
#define LAM_TIEMPO 0.05

struct MppiPlanner {
    Fluido* fluido;
    FluidoObstaculoEx* obs;
    double* obs_cos; /* cos/sin del angulo, precalculados al preparar */
    double* obs_sin;
    int nobs;
    double plan[MPPI_H][2];
    double seq[MPPI_K][MPPI_H][2];
    double coste[MPPI_K];
    uint64_t rng_estado;
    double gauss_reserva;
    int gauss_tiene_reserva;
};

/* --- RNG propio: splitmix64 + Box-Muller (secuencia != numpy) --- */
static uint64_t rng_u64(MppiPlanner* m) {
    uint64_t z = (m->rng_estado += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static double rng_uniforme(MppiPlanner* m) {
    /* (0,1] para que log() sea seguro */
    return 1.0 - (double)(rng_u64(m) >> 11) * (1.0 / 9007199254740992.0);
}

static double rng_gauss(MppiPlanner* m) {
    if (m->gauss_tiene_reserva) {
        m->gauss_tiene_reserva = 0;
        return m->gauss_reserva;
    }
    double u1 = rng_uniforme(m);
    double u2 = rng_uniforme(m);
    double r = sqrt(-2.0 * log(u1));
    double t = 2.0 * 3.14159265358979323846 * u2;
    m->gauss_reserva = r * sin(t);
    m->gauss_tiene_reserva = 1;
    return r * cos(t);
}

/* SDF exacta de circulo / rectangulo girado, como sdf_obs en
 * experimento.py y ai_planner.c (en doble precision, como Python). */
static double sdf_obs(double x, double y, const FluidoObstaculoEx* obs,
                      const double* obs_cos, const double* obs_sin, int n) {
    double d = 9.0;
    for (int i = 0; i < n; i++) {
        double di;
        if (obs[i].tipo == 0) {
            di = hypot(x - obs[i].cx, y - obs[i].cy) - obs[i].ax;
        } else {
            double dx = x - obs[i].cx, dy = y - obs[i].cy;
            double c = obs_cos[i], s = obs_sin[i];
            double lx = c * dx + s * dy, ly = -s * dx + c * dy;
            double qx = fabs(lx) - obs[i].ax, qy = fabs(ly) - obs[i].ay;
            double mx = qx > 0 ? qx : 0, my = qy > 0 ? qy : 0;
            double mn = qx > qy ? qx : qy;
            di = hypot(mx, my) + (mn < 0 ? mn : 0);
        }
        if (di < d) d = di;
    }
    return d;
}

MppiPlanner* mppi_crear(const char* pesos_hexabrain) {
    if (!pesos_hexabrain) return NULL;
    Fluido* f = fluido_crear(pesos_hexabrain, 64);
    if (!f) return NULL;
    MppiPlanner* m = (MppiPlanner*)calloc(1, sizeof(MppiPlanner));
    if (!m) {
        fluido_destruir(f);
        return NULL;
    }
    m->fluido = f;
    mppi_reiniciar(m, 1);
    return m;
}

void mppi_destruir(MppiPlanner* m) {
    if (!m) return;
    fluido_destruir(m->fluido);
    free(m->obs);
    free(m->obs_cos);
    free(m->obs_sin);
    free(m);
}

int mppi_preparar(MppiPlanner* m, const FluidoObstaculoEx* obs, int n, float re) {
    if (!m || n < 0 || (n > 0 && !obs)) return 0;
    FluidoObstaculoEx* copia = NULL;
    double* copia_cos = NULL;
    double* copia_sin = NULL;
    if (n > 0) {
        copia = (FluidoObstaculoEx*)malloc(sizeof(FluidoObstaculoEx) * (size_t)n);
        copia_cos = (double*)malloc(sizeof(double) * (size_t)n);
        copia_sin = (double*)malloc(sizeof(double) * (size_t)n);
        if (!copia || !copia_cos || !copia_sin) {
            free(copia);
            free(copia_cos);
            free(copia_sin);
            return 0;
        }
        memcpy(copia, obs, sizeof(FluidoObstaculoEx) * (size_t)n);
        for (int i = 0; i < n; i++) {
            copia_cos[i] = cos(obs[i].angulo);
            copia_sin[i] = sin(obs[i].angulo);
        }
    }
    free(m->obs);
    free(m->obs_cos);
    free(m->obs_sin);
    m->obs = copia;
    m->obs_cos = copia_cos;
    m->obs_sin = copia_sin;
    m->nobs = n;
    fluido_obstaculos_ex(m->fluido, obs, n);
    fluido_reynolds(m->fluido, re);
    fluido_paso(m->fluido, 1.0f / 60.0f);
    return 1;
}

void mppi_reiniciar(MppiPlanner* m, unsigned long long semilla) {
    if (!m) return;
    for (int h = 0; h < MPPI_H; h++) {
        m->plan[h][0] = VMAX * 0.7;
        m->plan[h][1] = 0.0;
    }
    m->rng_estado = (uint64_t)semilla;
    m->gauss_tiene_reserva = 0;
    m->gauss_reserva = 0.0;
}

void mppi_accion(MppiPlanner* m, float px, float py, float fx, float fy,
                 float* ax_out, float* ay_out) {
    if (!m || !ax_out || !ay_out) return;

    /* seq = plan + ruido gaussiano; seq[0] = plan sin ruido;
     * cada accion se recorta a VMAX (como en Python). El ruido de
     * seq[0] se genera y se descarta, igual que en experimento3.py. */
    for (int k = 0; k < MPPI_K; k++) {
        for (int h = 0; h < MPPI_H; h++) {
            double ax = m->plan[h][0] + rng_gauss(m) * SIGMA_A;
            double ay = m->plan[h][1] + rng_gauss(m) * SIGMA_A;
            if (k == 0) {
                ax = m->plan[h][0];
                ay = m->plan[h][1];
            }
            double n = hypot(ax, ay);
            double escala = VMAX / (n + 1e-12);
            if (escala > 1.0) escala = 1.0;
            m->seq[k][h][0] = ax * escala;
            m->seq[k][h][1] = ay * escala;
        }
    }

    /* coste_rollout con objetivo = fin (lam_paso=0,01,
     * lam_tiempo=0,05): el termino extra 0,1*dist a fin de
     * experimento3.py es cero cuando objetivo == fin. */
    double coste_min = 0.0;
    for (int k = 0; k < MPPI_K; k++) {
        double cx = px, cy = py, coste = 0.0, dmin_obj = 9.0;
        for (int h = 0; h < MPPI_H; h++) {
            float vx, vy;
            fluido_velocidad(m->fluido, (float)cx, (float)cy, &vx, &vy);
            double ax = m->seq[k][h][0], ay = m->seq[k][h][1];
            cx += DT * (ax + DRAG * vx);
            cy += DT * (ay + DRAG * vy);
            double d = sdf_obs(cx, cy, m->obs, m->obs_cos, m->obs_sin, m->nobs);
            double dg = hypot(cx - fx, cy - fy);
            if (dg < dmin_obj) dmin_obj = dg;
            coste += LAM_PASO * dg + 0.002 * (ax * ax + ay * ay);
            if (dg > 0.10) coste += LAM_TIEMPO;
            if (d < R_AG + 0.02) coste += 50.0 * (R_AG + 0.10 - d);
            if (fabs(cx) > 0.98) coste += 5.0;
            if (fabs(cy) > 0.98) coste += 5.0;
        }
        coste += dmin_obj + 0.3 * hypot(cx - fx, cy - fy);
        m->coste[k] = coste;
        if (k == 0 || coste < coste_min) coste_min = coste;
    }

    /* pesos softmax y nuevo plan = media ponderada de las seq */
    double suma_w = 0.0;
    double pesos[MPPI_K];
    for (int k = 0; k < MPPI_K; k++) {
        pesos[k] = exp(-(m->coste[k] - coste_min) / TEMP);
        suma_w += pesos[k];
    }
    double nuevo_plan[MPPI_H][2] = {{0.0, 0.0}};
    for (int k = 0; k < MPPI_K; k++) {
        double w = pesos[k] / suma_w;
        for (int h = 0; h < MPPI_H; h++) {
            nuevo_plan[h][0] += w * m->seq[k][h][0];
            nuevo_plan[h][1] += w * m->seq[k][h][1];
        }
    }
    memcpy(m->plan, nuevo_plan, sizeof(m->plan));

    double ax = m->plan[0][0], ay = m->plan[0][1];
    /* warm start: desplazar el plan un paso, repetir el ultimo */
    memmove(&m->plan[0], &m->plan[1], sizeof(double) * 2 * (MPPI_H - 1));
    m->plan[MPPI_H - 1][0] = m->plan[MPPI_H - 2][0];
    m->plan[MPPI_H - 1][1] = m->plan[MPPI_H - 2][1];

    *ax_out = (float)ax;
    *ay_out = (float)ay;
}

#ifdef MPPI_BENCH_MAIN
#include <stdio.h>
#include <time.h>

int main(int argc, char** argv) {
    const char* pesos = argc > 1 ? argv[1] : "../../../weights/hexa_weights_7d.bin";
    /* escena tipo de ai_planner.c: rectangulo girado + circulo, Re=200 */
    FluidoObstaculoEx obs[2] = {
        {-0.15f, 0.05f, 0.16f, 0.28f, 0.25f, 0, 0, 1},
        { 0.35f,-0.15f, 0.18f, 0.18f, 0.0f,  0, 0, 0},
    };
    MppiPlanner* m = mppi_crear(pesos);
    MppiPlanner* m2 = mppi_crear(pesos);
    if (!m || !m2) {
        fprintf(stderr, "no carga pesos\n");
        mppi_destruir(m);
        mppi_destruir(m2);
        return 1;
    }
    if (!mppi_preparar(m, obs, 2, 200.0f) || !mppi_preparar(m2, obs, 2, 200.0f)) {
        fprintf(stderr, "no prepara escena\n");
        mppi_destruir(m);
        mppi_destruir(m2);
        return 1;
    }

    /* determinismo con la misma semilla + |a| <= VMAX siempre */
    mppi_reiniciar(m, 1);
    mppi_reiniciar(m2, 1);
    double max_norma = 0.0;
    int determinista = 1;
    for (int i = 0; i < 200; i++) {
        float px = -0.8f + 1.6f * (float)(i % 100) / 100.0f;
        float py = -0.5f + (float)(i % 37) / 37.0f;
        float ax, ay, bx, by;
        mppi_accion(m, px, py, 0.85f, 0.0f, &ax, &ay);
        mppi_accion(m2, px, py, 0.85f, 0.0f, &bx, &by);
        if (ax != bx || ay != by) determinista = 0;
        double norma = hypot(ax, ay);
        if (norma > max_norma) max_norma = norma;
    }
    printf("determinismo misma semilla (200 decisiones): %s\n",
           determinista ? "ok" : "FALLO");
    printf("max |a| en la comprobacion: %.6f (VMAX %.2f): %s\n",
           max_norma, VMAX, max_norma <= VMAX + 1e-6 ? "ok" : "FALLO");
    if (!determinista || max_norma > VMAX + 1e-6) {
        mppi_destruir(m);
        mppi_destruir(m2);
        return 1;
    }

    mppi_reiniciar(m, 1);
    float ax, ay;
    mppi_accion(m, -0.8f, 0.02f, 0.85f, 0.0f, &ax, &ay);
    printf("accion inicial: %.3f %.3f\n", ax, ay);
    const int N = 3000;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    double suma = 0;
    for (int i = 0; i < N; i++) {
        float px = -0.8f + 1.6f * (float)(i % 100) / 100.0f;
        float py = -0.5f + (float)(i % 37) / 37.0f;
        mppi_accion(m, px, py, 0.85f, 0.0f, &ax, &ay);
        suma += ax + ay;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = ((t1.tv_sec - t0.tv_sec) * 1e3 +
                 (t1.tv_nsec - t0.tv_nsec) / 1e6) / N;
    printf("ms/decision MPPI en C puro (K=64, H=8, 512 consultas): %.4f "
           "(suma %.2f, VM compartida)\n", ms, suma);
    mppi_destruir(m);
    mppi_destruir(m2);
    return 0;
}
#endif
