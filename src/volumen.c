/* HexaTitan 0.14: modo volumen 3D + Galileo 3D. Autor: Didac.
   Integracion del prototipo hexatitan3d (fases 0-2) en el motor:
   misma red HX3D y mismas entradas que modelo3d.py, mezcla
   multi-obstaculo tau=0,25/umbral 0,35 calibrada en fase 2 (la
   demo del prototipo usaba tau=0,15 por defecto; aqui manda el
   valor calibrado contra el solver). Inferencia AVX2+FMA con
   despacho en tiempo de ejecucion y respaldo SSE2/escalar, para
   no exigir AVX2 a toda la libreria; pesos y buffers alineados
   a 32 B. Campo en rejilla con banda estrecha y cacheado (es
   estacionario); consultas por punto/lote exactas sin banda. */
#define _POSIX_C_SOURCE 200112L
#include "../include/volumen.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#if defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#define VOL_X86 1
#endif

#define IN3 20
#define OUT3 4
#define MAXOBS 16
#define TAU_MEZCLA 0.25f
#define UMBRAL_MEZCLA 0.35f

typedef struct {
    int H, E, rank;
    float *gate_w, *gate_b, *w1, *b1, *a2, *b2m, *b2, *w3, *b3;
    void* bloque;
} Red3;

typedef struct {
    VolumenObstaculo o;
    float R[9];      /* orientacion: mundo = R local, por filas */
    float vx, vy, vz; /* velocidad del obstaculo (Galileo 3D) */
    float Q[9];      /* marco canonico: columnas ex,ey,ez por
                        filas; ex = flujo relativo normalizado,
                        ey = vertical proyectada (sin ambiguedad
                        de roll), ez = ex x ey */
    float esc;       /* modulo del flujo relativo */
    float yaw_c, pitch_c, roll_c; /* orientacion canonica */
} Obs3;

struct Volumen {
    Red3 red;
    int nx, ny, nz, nobs, banda, campo_sucio;
    float re;
    Obs3 obs[MAXOBS];
    float *vx, *vy, *vz, *pr, *sdf, *humo, *humo2;
    int ruta; /* 0 escalar, 1 SSE2, 2 AVX2+FMA */
};

static void* malloc32(size_t n) {
    void* p = NULL;
    if (posix_memalign(&p, 32, n ? n : 32) != 0) return NULL;
    return p;
}
static float clampf(float x, float a, float b) {
    return x < a ? a : (x > b ? b : x);
}

/* ---------- carga HX3D (layout intercalado por experto) ---------- */
static int red_cargar(Red3* r, const char* ruta) {
    FILE* f = fopen(ruta, "rb");
    if (!f) return -1;
    unsigned int hdr[7];
    if (fread(hdr, 4, 7, f) != 7 || hdr[0] != 0x44335848u ||
        hdr[1] != 1 || hdr[2] != IN3 || hdr[6] != OUT3) {
        fclose(f); return -1;
    }
    r->H = (int)hdr[3]; r->E = (int)hdr[4]; r->rank = (int)hdr[5];
    int H = r->H, E = r->E, rk = r->rank;
    if (H < 4 || H > 128 || E < 1 || E > 16 || rk < 1 || rk > 64) {
        fclose(f); return -1;
    }
    size_t n_gate = IN3 * E, n_w1 = (size_t)E * IN3 * H,
           n_a2 = (size_t)E * H * rk, n_b2m = (size_t)E * rk * H,
           n_w3 = (size_t)E * H * OUT3;
    size_t tot = n_gate + E + n_w1 + (size_t)E * H + n_a2 + n_b2m +
                 (size_t)E * H + n_w3 + (size_t)E * OUT3;
    r->bloque = malloc32(tot * sizeof(float));
    float* tmp = malloc32(tot * sizeof(float));
    if (!r->bloque || !tmp || fread(tmp, 4, tot, f) != tot ||
        fgetc(f) != EOF) {
        fclose(f); free(r->bloque); free(tmp); r->bloque = NULL;
        return -1;
    }
    fclose(f);
    float* p = r->bloque;
    r->gate_w = p; p += n_gate; r->gate_b = p; p += E;
    r->w1 = p; p += n_w1;       r->b1 = p; p += E * H;
    r->a2 = p; p += n_a2;       r->b2m = p; p += n_b2m;
    r->b2 = p; p += E * H;      r->w3 = p; p += n_w3;
    r->b3 = p;
    memcpy(r->gate_w, tmp, (n_gate + E) * 4);
    float* q = tmp + n_gate + E;
    for (int e = 0; e < E; e++) {
        memcpy(r->w1 + (size_t)e * IN3 * H, q, IN3 * H * 4); q += IN3 * H;
        memcpy(r->b1 + e * H, q, H * 4); q += H;
        memcpy(r->a2 + (size_t)e * H * rk, q, (size_t)H * rk * 4);
        q += (size_t)H * rk;
        memcpy(r->b2m + (size_t)e * rk * H, q, (size_t)rk * H * 4);
        q += (size_t)rk * H;
        memcpy(r->b2 + e * H, q, H * 4); q += H;
        memcpy(r->w3 + (size_t)e * H * OUT3, q, (size_t)H * OUT3 * 4);
        q += (size_t)H * OUT3;
        memcpy(r->b3 + e * OUT3, q, OUT3 * 4); q += OUT3;
    }
    free(tmp);
    return 0;
}

/* ---------- inferencia Eco Top-1 ---------- */
static float fast_tanh_esc(float x) {
    if (x < -3.0f) return -1.0f; /* racional(3)=1, igual que SIMD */
    if (x > 3.0f) return 1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
static int experto(const Red3* r, const float* in) {
    float logits[16];
    for (int e = 0; e < r->E; e++) logits[e] = r->gate_b[e];
    for (int i = 0; i < IN3; i++)
        for (int e = 0; e < r->E; e++)
            logits[e] += in[i] * r->gate_w[i * r->E + e];
    int best = 0;
    for (int e = 1; e < r->E; e++)
        if (logits[e] > logits[best]) best = e;
    return best;
}
static void salida(const Red3* r, int best, const float* h2,
                   float* out) {
    for (int k = 0; k < OUT3; k++) out[k] = r->b3[best * OUT3 + k];
    for (int i = 0; i < r->H; i++) {
        const float* w = r->w3 + ((size_t)best * r->H + i) * OUT3;
        for (int k = 0; k < OUT3; k++) out[k] += h2[i] * w[k];
    }
}
static void infer_escalar(const Red3* r, const float* in, float* out) {
    int H = r->H, rk = r->rank, best = experto(r, in);
    float h1[128], h2[128], tmp[64];
    for (int j = 0; j < H; j++) h1[j] = r->b1[best * H + j];
    for (int i = 0; i < IN3; i++) {
        const float* w = r->w1 + ((size_t)best * IN3 + i) * H;
        for (int j = 0; j < H; j++) h1[j] += in[i] * w[j];
    }
    for (int j = 0; j < H; j++) h1[j] = fast_tanh_esc(h1[j]);
    for (int k = 0; k < rk; k++) {
        tmp[k] = 0;
        for (int i = 0; i < H; i++)
            tmp[k] += h1[i] * r->a2[((size_t)best * H + i) * rk + k];
    }
    for (int j = 0; j < H; j++) h2[j] = r->b2[best * H + j];
    for (int k = 0; k < rk; k++) {
        const float* w = r->b2m + ((size_t)best * rk + k) * H;
        for (int j = 0; j < H; j++) h2[j] += tmp[k] * w[j];
    }
    for (int j = 0; j < H; j++) h2[j] = fast_tanh_esc(h2[j]);
    salida(r, best, h2, out);
}

#ifdef VOL_X86
__attribute__((target("sse2")))
static void axpy_sse(float* h, const float* w, float x, int H) {
    __m128 xv = _mm_set1_ps(x);
    for (int j = 0; j < H; j += 4)
        _mm_storeu_ps(&h[j], _mm_add_ps(_mm_loadu_ps(&h[j]),
                      _mm_mul_ps(xv, _mm_loadu_ps(&w[j]))));
}
__attribute__((target("sse2")))
static void tanh_sse(float* h, int H) {
    for (int j = 0; j < H; j += 4) {
        __m128 x = _mm_loadu_ps(&h[j]);
        x = _mm_max_ps(_mm_set1_ps(-3.0f),
                       _mm_min_ps(_mm_set1_ps(3.0f), x));
        __m128 x2 = _mm_mul_ps(x, x);
        __m128 num = _mm_mul_ps(x, _mm_add_ps(_mm_set1_ps(27.0f), x2));
        __m128 den = _mm_add_ps(_mm_set1_ps(27.0f),
                                _mm_mul_ps(_mm_set1_ps(9.0f), x2));
        _mm_storeu_ps(&h[j], _mm_div_ps(num, den));
    }
}
__attribute__((target("avx2,fma")))
static void axpy_avx(float* h, const float* w, float x, int H) {
    __m256 xv = _mm256_set1_ps(x);
    for (int j = 0; j < H; j += 8)
        _mm256_storeu_ps(&h[j],
            _mm256_fmadd_ps(xv, _mm256_loadu_ps(&w[j]),
                            _mm256_loadu_ps(&h[j])));
}
__attribute__((target("avx2,fma")))
static void tanh_avx(float* h, int H) {
    for (int j = 0; j < H; j += 8) {
        __m256 x = _mm256_loadu_ps(&h[j]);
        x = _mm256_max_ps(_mm256_set1_ps(-3.0f),
                          _mm256_min_ps(_mm256_set1_ps(3.0f), x));
        __m256 x2 = _mm256_mul_ps(x, x);
        __m256 num = _mm256_mul_ps(x,
                        _mm256_add_ps(_mm256_set1_ps(27.0f), x2));
        __m256 den = _mm256_fmadd_ps(_mm256_set1_ps(9.0f), x2,
                                     _mm256_set1_ps(27.0f));
        _mm256_storeu_ps(&h[j], _mm256_div_ps(num, den));
    }
}
#endif

static void infer_simd(const Volumen* v, const float* in, float* out) {
    const Red3* r = &v->red;
    if (v->ruta == 0) { infer_escalar(r, in, out); return; }
#ifdef VOL_X86
    int H = r->H, rk = r->rank, best = experto(r, in);
    float h1[128], h2[128], tmp[64];
    for (int j = 0; j < H; j++) h1[j] = r->b1[best * H + j];
    for (int i = 0; i < IN3; i++) {
        const float* w = r->w1 + ((size_t)best * IN3 + i) * H;
        if (v->ruta == 2) axpy_avx(h1, w, in[i], H);
        else axpy_sse(h1, w, in[i], H);
    }
    if (v->ruta == 2) tanh_avx(h1, H); else tanh_sse(h1, H);
    for (int k = 0; k < rk; k++) tmp[k] = 0;
    for (int i = 0; i < H; i++) {
        const float* a = r->a2 + ((size_t)best * H + i) * rk;
        for (int k = 0; k < rk; k++) tmp[k] += h1[i] * a[k];
    }
    for (int j = 0; j < H; j++) h2[j] = r->b2[best * H + j];
    for (int k = 0; k < rk; k++) {
        const float* w = r->b2m + ((size_t)best * rk + k) * H;
        if (v->ruta == 2) axpy_avx(h2, w, tmp[k], H);
        else axpy_sse(h2, w, tmp[k], H);
    }
    if (v->ruta == 2) tanh_avx(h2, H); else tanh_sse(h2, H);
    salida(r, best, h2, out);
#else
    infer_escalar(r, in, out);
#endif
}

/* ---------- geometria: SDF exacta y entradas de la red ---------- */
static void obs_init(Obs3* ob) {
    const VolumenObstaculo* o = &ob->o;
    float cy = cosf(o->yaw), sy = sinf(o->yaw);
    float cp = cosf(o->pitch), sp = sinf(o->pitch);
    float cr = cosf(o->roll), sr = sinf(o->roll);
    float* R = ob->R; /* Ry(yaw) Rz(pitch) Rx(roll), por filas */
    R[0] = cy * cp;  R[1] = -cy * sp * cr + sy * sr;
    R[2] = cy * sp * sr + sy * cr;
    R[3] = sp;       R[4] = cp * cr;  R[5] = -cp * sr;
    R[6] = -sy * cp; R[7] = sy * sp * cr + cy * sr;
    R[8] = -sy * sp * sr + cy * cr;
    /* Galileo 3D: marco del flujo relativo con vertical fijada */
    float urx = 1.0f - ob->vx, ury = -ob->vy, urz = -ob->vz;
    ob->esc = sqrtf(urx * urx + ury * ury + urz * urz);
    float exx = 1, exy = 0, exz = 0;
    if (ob->esc > 1e-6f) {
        exx = urx / ob->esc; exy = ury / ob->esc; exz = urz / ob->esc;
    }
    float upx = 0, upy = 1, upz = 0;
    if (fabsf(exy) > 0.95f) { upx = 0; upy = 0; upz = 1; }
    float d = upx * exx + upy * exy + upz * exz;
    float eyx = upx - d * exx, eyy = upy - d * exy,
          eyz = upz - d * exz;
    float ne = sqrtf(eyx * eyx + eyy * eyy + eyz * eyz) + 1e-12f;
    eyx /= ne; eyy /= ne; eyz /= ne;
    float ezx = exy * eyz - exz * eyy;
    float ezy = exz * eyx - exx * eyz;
    float ezz = exx * eyy - exy * eyx;
    float* Q = ob->Q;
    Q[0] = exx; Q[1] = eyx; Q[2] = ezx;
    Q[3] = exy; Q[4] = eyy; Q[5] = ezy;
    Q[6] = exz; Q[7] = eyz; Q[8] = ezz;
    /* orientacion canonica Rc = Q^T R, descompuesta a
       yaw/pitch/roll (R = Ry(yaw) Rz(pitch) Rx(roll)) */
    if (o->tipo == 0) {
        ob->yaw_c = ob->pitch_c = ob->roll_c = 0;
    } else {
        float rc00 = Q[0] * R[0] + Q[3] * R[3] + Q[6] * R[6];
        float rc10 = Q[1] * R[0] + Q[4] * R[3] + Q[7] * R[6];
        float rc20 = Q[2] * R[0] + Q[5] * R[3] + Q[8] * R[6];
        float rc11 = Q[1] * R[1] + Q[4] * R[4] + Q[7] * R[7];
        float rc12 = Q[1] * R[2] + Q[4] * R[5] + Q[8] * R[8];
        ob->pitch_c = asinf(clampf(rc10, -1.0f, 1.0f));
        if (fabsf(cosf(ob->pitch_c)) > 1e-4f) {
            ob->yaw_c = atan2f(-rc20, rc00);
            ob->roll_c = atan2f(-rc12, rc11);
        } else { ob->yaw_c = 0; ob->roll_c = 0; }
    }
}
static float obs_sdf(const Obs3* ob, float x, float y, float z,
                     float* lx, float* ly, float* lz) {
    const VolumenObstaculo* o = &ob->o;
    float dx = x - o->cx, dy = y - o->cy, dz = z - o->cz;
    if (o->tipo == 0) {
        *lx = dx; *ly = dy; *lz = dz;
        return sqrtf(dx * dx + dy * dy + dz * dz) - o->ax;
    }
    const float* R = ob->R;
    *lx = R[0] * dx + R[3] * dy + R[6] * dz;
    *ly = R[1] * dx + R[4] * dy + R[7] * dz;
    *lz = R[2] * dx + R[5] * dy + R[8] * dz;
    if (o->tipo == 2) {
        float h = fmaxf(o->ay - o->ax, 0.0f);
        float gy = *ly - clampf(*ly, -h, h);
        return sqrtf(*lx * *lx + gy * gy + *lz * *lz) - o->ax;
    }
    float qx = fabsf(*lx) - o->ax, qy = fabsf(*ly) - o->ay,
          qz = fabsf(*lz) - o->az;
    float ox = fmaxf(qx, 0), oy = fmaxf(qy, 0), oz = fmaxf(qz, 0);
    return sqrtf(ox * ox + oy * oy + oz * oz) +
           fminf(fmaxf(qx, fmaxf(qy, qz)), 0.0f);
}
static void obs_entrada(const Volumen* v, const Obs3* ob,
                        float x, float y, float z, float sdf,
                        float lx, float ly, float lz, float* in) {
    const VolumenObstaculo* o = &ob->o;
    float gx = 0, gy = 0, gz = 0;
    if (o->tipo == 0) {
        float n = sqrtf(lx * lx + ly * ly + lz * lz) + 1e-12f;
        gx = lx / n; gy = ly / n; gz = lz / n;
    } else {
        if (o->tipo == 2) {
            float h = fmaxf(o->ay - o->ax, 0.0f);
            gy = ly - clampf(ly, -h, h); gx = lx; gz = lz;
            float n = sqrtf(gx * gx + gy * gy + gz * gz);
            if (n < 1e-9f) { gx = 1; n = 1; }
            gx /= n; gy /= n; gz /= n;
        } else {
            float qx = fabsf(lx) - o->ax, qy = fabsf(ly) - o->ay,
                  qz = fabsf(lz) - o->az;
            if (sdf > 0) {
                gx = fmaxf(qx, 0) * (lx > 0 ? 1 : -1);
                gy = fmaxf(qy, 0) * (ly > 0 ? 1 : -1);
                gz = fmaxf(qz, 0) * (lz > 0 ? 1 : -1);
                float n = sqrtf(gx * gx + gy * gy + gz * gz) + 1e-12f;
                gx /= n; gy /= n; gz /= n;
            } else if (qx > qy && qx > qz) gx = lx > 0 ? 1 : -1;
            else if (qy > qz) gy = ly > 0 ? 1 : -1;
            else gz = lz > 0 ? 1 : -1;
        }
        const float* R = ob->R;
        float nx = R[0] * gx + R[1] * gy + R[2] * gz;
        float ny = R[3] * gx + R[4] * gy + R[5] * gz;
        float nz = R[6] * gx + R[7] * gy + R[8] * gz;
        gx = nx; gy = ny; gz = nz;
    }
    in[0] = x; in[1] = y; in[2] = z;
    in[3] = 0.0f; /* sin(2t): campo estacionario, invarianza
                     entrenada con t aleatorio (fase 1) */
    in[4] = (v->re - 250.0f) / 250.0f;
    in[5] = clampf(sdf, -1.0f, 1.0f);
    in[6] = gx; in[7] = gy; in[8] = gz;
    in[9] = o->tipo == 0 ? 1.0f : 0.0f;
    in[10] = o->tipo == 1 ? 1.0f : 0.0f; /* capsula: (0,0) */
    in[11] = o->ax; in[12] = o->ay; in[13] = o->az;
    in[14] = o->yaw; in[15] = o->pitch; in[16] = o->roll;
    in[17] = 0.5f * lx; in[18] = 0.5f * ly; in[19] = 0.5f * lz;
}

/* Campo de UN obstaculo en un punto, ya en el laboratorio.
   Sin velocidad es el camino historico exacto. Con velocidad,
   Galileo 3D: entradas en el marco canonico (punto y normal
   rotados con Q^T alrededor del centro, orientacion canonica,
   Re efectivo) y salida u_lab = V + esc * Q * u_canonica,
   p_lab = esc^2 * p_canonica. Las coordenadas locales y la
   SDF son invariantes por la rotacion. */
static void eval_uno(const Volumen* v, const Obs3* ob,
                     float x, float y, float z, float sdf,
                     float lx, float ly, float lz, float* out) {
    float in[IN3];
    obs_entrada(v, ob, x, y, z, sdf, lx, ly, lz, in);
    if (ob->vx == 0 && ob->vy == 0 && ob->vz == 0) {
        infer_simd(v, in, out);
        return;
    }
    const float* Q = ob->Q;
    const VolumenObstaculo* o = &ob->o;
    float dx = x - o->cx, dy = y - o->cy, dz = z - o->cz;
    in[0] = o->cx + Q[0] * dx + Q[3] * dy + Q[6] * dz;
    in[1] = o->cy + Q[1] * dx + Q[4] * dy + Q[7] * dz;
    in[2] = o->cz + Q[2] * dx + Q[5] * dy + Q[8] * dz;
    float re_ef = clampf(v->re * ob->esc, 30.0f, 300.0f);
    in[4] = (re_ef - 250.0f) / 250.0f;
    float nx = in[6], ny = in[7], nz = in[8];
    in[6] = Q[0] * nx + Q[3] * ny + Q[6] * nz;
    in[7] = Q[1] * nx + Q[4] * ny + Q[7] * nz;
    in[8] = Q[2] * nx + Q[5] * ny + Q[8] * nz;
    in[14] = ob->yaw_c; in[15] = ob->pitch_c; in[16] = ob->roll_c;
    float uc[OUT3];
    infer_simd(v, in, uc);
    out[0] = ob->vx + ob->esc * (Q[0] * uc[0] + Q[1] * uc[1] +
                                 Q[2] * uc[2]);
    out[1] = ob->vy + ob->esc * (Q[3] * uc[0] + Q[4] * uc[1] +
                                 Q[5] * uc[2]);
    out[2] = ob->vz + ob->esc * (Q[6] * uc[0] + Q[7] * uc[1] +
                                 Q[8] * uc[2]);
    out[3] = ob->esc * ob->esc * uc[3];
    /* Correccion de suelo (calibrada contra solver en 0.14,
       delta=0,12): en el laboratorio el suelo esta quieto y el
       campo canonico daria u=V en y=-1; se resta la capa
       V*exp(-(y+1)/delta). Dentro del solido manda despues la
       proyeccion dura con la velocidad del obstaculo. */
    float capa = expf(-(y + 1.0f) / 0.12f);
    out[0] -= ob->vx * capa;
    out[1] -= ob->vy * capa;
    out[2] -= ob->vz * capa;
}

/* Campo exacto en un punto: mezcla de los dos obstaculos mas
   cercanos si el segundo pesa (sdf2-sdf1<umbral), proyeccion
   dura dentro del solido (velocidad del obstaculo mas cercano)
   y bajo el suelo. out = vx,vy,vz,p. */
static float eval_punto(const Volumen* v, float x, float y, float z,
                        float* out) {
    out[0] = 1; out[1] = 0; out[2] = 0; out[3] = 0;
    if (v->nobs == 0) return 1e9f;
    float sdfs[MAXOBS]={0}, lxs[MAXOBS]={0}, lys[MAXOBS]={0}, lzs[MAXOBS]={0};
    int cerca = 0, segundo = -1;
    for (int i = 0; i < v->nobs; i++) {
        sdfs[i] = obs_sdf(&v->obs[i], x, y, z,
                          &lxs[i], &lys[i], &lzs[i]);
        if (sdfs[i] < sdfs[cerca]) cerca = i;
    }
    for (int i = 0; i < v->nobs; i++)
        if (i != cerca && (segundo < 0 || sdfs[i] < sdfs[segundo]))
            segundo = i;
    eval_uno(v, &v->obs[cerca], x, y, z, sdfs[cerca],
             lxs[cerca], lys[cerca], lzs[cerca], out);
    if (segundo >= 0 && sdfs[cerca] >= 0 &&
        sdfs[segundo] - sdfs[cerca] < UMBRAL_MEZCLA) {
        float out2[OUT3];
        eval_uno(v, &v->obs[segundo], x, y, z, sdfs[segundo],
                 lxs[segundo], lys[segundo], lzs[segundo], out2);
        float w1 = expf(-fmaxf(sdfs[cerca], 0) / TAU_MEZCLA);
        float w2 = expf(-fmaxf(sdfs[segundo], 0) / TAU_MEZCLA);
        float a = w1 / (w1 + w2);
        for (int k = 0; k < OUT3; k++)
            out[k] = out[k] * a + out2[k] * (1 - a);
    }
    if (sdfs[cerca] < 0) {
        out[0] = v->obs[cerca].vx;
        out[1] = v->obs[cerca].vy;
        out[2] = v->obs[cerca].vz;
    }
    if (y <= -1.0f)
        out[0] = out[1] = out[2] = 0;
    return sdfs[cerca];
}

/* ---------- API publica ---------- */
Volumen* volumen_crear(const char* pesos, int nx, int ny, int nz) {
    if (!pesos || nx < 8 || ny < 8 || nz < 8 ||
        nx > 128 || ny > 128 || nz > 128 ||
        (size_t)nx * ny * nz > 2097152) return NULL;
    Volumen* v = calloc(1, sizeof(Volumen));
    if (!v) return NULL;
    if (red_cargar(&v->red, pesos) != 0) { free(v); return NULL; }
    v->nx = nx; v->ny = ny; v->nz = nz; v->re = 100.0f;
    v->campo_sucio = 1;
#ifdef VOL_X86
    __builtin_cpu_init();
    if (v->red.H % 8 == 0 && __builtin_cpu_supports("avx2") &&
        __builtin_cpu_supports("fma")) v->ruta = 2;
    else if (v->red.H % 4 == 0 && __builtin_cpu_supports("sse2"))
        v->ruta = 1;
#endif
    size_t N = (size_t)nx * ny * nz;
    v->vx = malloc32(N * 4); v->vy = malloc32(N * 4);
    v->vz = malloc32(N * 4); v->pr = malloc32(N * 4);
    v->sdf = malloc32(N * 4);
    v->humo = malloc32(N * 4); v->humo2 = malloc32(N * 4);
    if (!v->vx || !v->vy || !v->vz || !v->pr || !v->sdf ||
        !v->humo || !v->humo2) { volumen_destruir(v); return NULL; }
    memset(v->humo, 0, N * 4); memset(v->humo2, 0, N * 4);
    return v;
}
void volumen_destruir(Volumen* v) {
    if (!v) return;
    free(v->red.bloque);
    free(v->vx); free(v->vy); free(v->vz); free(v->pr);
    free(v->sdf); free(v->humo); free(v->humo2);
    free(v);
}
static void volumen_fijar(Volumen* v, const VolumenObstaculo* obs,
                          const float* vels, int n) {
    if (!v) return;
    if (!obs || n <= 0) { v->nobs = 0; v->campo_sucio = 1; return; }
    if (n > MAXOBS) n = MAXOBS;
    /* sin cambios no se recalcula el campo: en Unity los
       obstaculos estaticos se reenvian cada fotograma */
    if (n == v->nobs) {
        int igual = 1;
        for (int i = 0; i < n && igual; i++) {
            const float* a = (const float*)&v->obs[i].o;
            const float* b = (const float*)&obs[i];
            for (int k = 0; k < 9; k++)
                if (fabsf(a[k] - b[k]) > 1e-6f) igual = 0;
            if (v->obs[i].o.tipo != obs[i].tipo) igual = 0;
            float vx = vels ? vels[3 * i] : 0;
            float vy = vels ? vels[3 * i + 1] : 0;
            float vz = vels ? vels[3 * i + 2] : 0;
            if (fabsf(v->obs[i].vx - vx) > 1e-6f ||
                fabsf(v->obs[i].vy - vy) > 1e-6f ||
                fabsf(v->obs[i].vz - vz) > 1e-6f) igual = 0;
        }
        if (igual) return;
    }
    v->nobs = n;
    for (int i = 0; i < n; i++) {
        v->obs[i].o = obs[i];
        if (v->obs[i].o.tipo < 0 || v->obs[i].o.tipo > 2)
            v->obs[i].o.tipo = 1;
        v->obs[i].vx = vels && isfinite(vels[3 * i]) ?
                       vels[3 * i] : 0;
        v->obs[i].vy = vels && isfinite(vels[3 * i + 1]) ?
                       vels[3 * i + 1] : 0;
        v->obs[i].vz = vels && isfinite(vels[3 * i + 2]) ?
                       vels[3 * i + 2] : 0;
        obs_init(&v->obs[i]);
    }
    v->campo_sucio = 1;
}
void volumen_obstaculos(Volumen* v, const VolumenObstaculo* obs,
                        int n) {
    volumen_fijar(v, obs, NULL, n);
}
void volumen_obstaculos_ex(Volumen* v,
                           const VolumenObstaculoEx* obs, int n) {
    if (!v) return;
    if (!obs || n <= 0) { volumen_fijar(v, NULL, NULL, 0); return; }
    if (n > MAXOBS) n = MAXOBS;
    VolumenObstaculo base[MAXOBS];
    float vels[3 * MAXOBS];
    for (int i = 0; i < n; i++) {
        base[i].cx = obs[i].cx; base[i].cy = obs[i].cy;
        base[i].cz = obs[i].cz; base[i].ax = obs[i].ax;
        base[i].ay = obs[i].ay; base[i].az = obs[i].az;
        base[i].yaw = obs[i].yaw; base[i].pitch = obs[i].pitch;
        base[i].roll = obs[i].roll; base[i].tipo = obs[i].tipo;
        vels[3 * i] = obs[i].vx; vels[3 * i + 1] = obs[i].vy;
        vels[3 * i + 2] = obs[i].vz;
    }
    volumen_fijar(v, base, vels, n);
}
void volumen_reynolds(Volumen* v, float re) {
    if (!v || !isfinite(re)) return;
    float r = clampf(re, 30.0f, 300.0f);
    if (r != v->re) { v->re = r; v->campo_sucio = 1; }
}
int volumen_voxeles_banda(const Volumen* v) {
    return v ? v->banda : 0;
}
const char* volumen_ruta_simd(const Volumen* v) {
    if (!v) return "escalar";
    return v->ruta == 2 ? "AVX2+FMA" :
           v->ruta == 1 ? "SSE2" : "escalar";
}
float volumen_paridad_simd(Volumen* v, int n) {
    if (!v || n <= 0 || v->ruta == 0) return 0.0f;
    unsigned s = 999; float maxdif = 0;
    for (int i = 0; i < n; i++) {
        float in[IN3], o1[OUT3], o2[OUT3];
        for (int k = 0; k < IN3; k++) {
            s = s * 1664525u + 1013904223u;
            in[k] = 2.0f * ((s >> 8) & 0xffffff) / 16777216.0f - 1.0f;
        }
        infer_escalar(&v->red, in, o1);
        infer_simd(v, in, o2);
        for (int k = 0; k < OUT3; k++) {
            float d = fabsf(o1[k] - o2[k]);
            if (d > maxdif) maxdif = d;
        }
    }
    return maxdif;
}

void volumen_actualizar_campo(Volumen* v) {
    if (!v) return;
    int nx = v->nx, ny = v->ny, nz = v->nz, banda = 0;
#pragma omp parallel for schedule(static) reduction(+:banda)
    for (int iz = 0; iz < nz; iz++)
    for (int iy = 0; iy < ny; iy++)
    for (int ix = 0; ix < nx; ix++) {
        float x = -1 + 2.0f * (ix + 0.5f) / nx;
        float y = -1 + 2.0f * (iy + 0.5f) / ny;
        float z = -1 + 2.0f * (iz + 0.5f) / nz;
        size_t idx = ((size_t)iz * ny + iy) * nx + ix;
        float smin = 1e9f;
        int en_estela = 0;
        for (int i = 0; i < v->nobs; i++) {
            float lx, ly, lz;
            float sd = obs_sdf(&v->obs[i], x, y, z, &lx, &ly, &lz);
            if (sd < smin) smin = sd;
            const VolumenObstaculo* o = &v->obs[i].o;
            /* caja de estela por obstaculo (generaliza la de la
               demo del prototipo, que era de una sola escena);
               con Galileo la estela va en la direccion del
               flujo relativo (eje ex del marco canonico) */
            if (v->obs[i].vx == 0 && v->obs[i].vy == 0 &&
                v->obs[i].vz == 0) {
                if (x > o->cx - o->ax &&
                    fabsf(z - o->cz) < o->az + 0.35f &&
                    y < o->cy + o->ay + 0.20f)
                    en_estela = 1;
            } else {
                float dx = x - o->cx, dy = y - o->cy,
                      dz = z - o->cz;
                const float* Q = v->obs[i].Q;
                float along = Q[0] * dx + Q[3] * dy + Q[6] * dz;
                float lat2 = dx * dx + dy * dy + dz * dz -
                             along * along;
                float rlat = fmaxf(o->ax, o->az) + 0.40f;
                if (along > -0.30f && lat2 < rlat * rlat &&
                    y < o->cy + o->ay + 0.25f)
                    en_estela = 1;
                if (sd < 0.35f) en_estela = 1;
            }
        }
        v->sdf[idx] = smin;
        if (v->nobs == 0 || (smin >= 0.20f && !en_estela)) {
            v->vx[idx] = 1; v->vy[idx] = 0;
            v->vz[idx] = 0; v->pr[idx] = 0;
            continue;
        }
        banda++;
        float out[OUT3];
        eval_punto(v, x, y, z, out);
        v->vx[idx] = out[0]; v->vy[idx] = out[1];
        v->vz[idx] = out[2]; v->pr[idx] = out[3];
    }
    v->banda = banda;
    v->campo_sucio = 0;
}

void volumen_emitir(Volumen* v, float x, float y, float z,
                    float radio, float cantidad) {
    if (!v || radio <= 0 || !isfinite(cantidad)) return;
    int nx = v->nx, ny = v->ny, nz = v->nz;
    int ix0 = (int)floorf((x - radio + 1) * 0.5f * nx);
    int ix1 = (int)ceilf((x + radio + 1) * 0.5f * nx);
    int iy0 = (int)floorf((y - radio + 1) * 0.5f * ny);
    int iy1 = (int)ceilf((y + radio + 1) * 0.5f * ny);
    int iz0 = (int)floorf((z - radio + 1) * 0.5f * nz);
    int iz1 = (int)ceilf((z + radio + 1) * 0.5f * nz);
    ix0 = ix0 < 0 ? 0 : ix0; ix1 = ix1 > nx ? nx : ix1;
    iy0 = iy0 < 0 ? 0 : iy0; iy1 = iy1 > ny ? ny : iy1;
    iz0 = iz0 < 0 ? 0 : iz0; iz1 = iz1 > nz ? nz : iz1;
    for (int iz = iz0; iz < iz1; iz++)
    for (int iy = iy0; iy < iy1; iy++)
    for (int ix = ix0; ix < ix1; ix++) {
        float px = -1 + 2.0f * (ix + 0.5f) / nx;
        float py = -1 + 2.0f * (iy + 0.5f) / ny;
        float pz = -1 + 2.0f * (iz + 0.5f) / nz;
        float d2 = (px - x) * (px - x) + (py - y) * (py - y) +
                   (pz - z) * (pz - z);
        if (d2 < radio * radio)
            v->humo[((size_t)iz * ny + iy) * nx + ix] +=
                cantidad * expf(-d2 / (radio * radio * 0.5f));
    }
}
void volumen_emitir_por_segundo(Volumen* v, float x, float y, float z,
                                float radio, float por_segundo,
                                float dt) {
    if (dt > 0) volumen_emitir(v, x, y, z, radio, por_segundo * dt);
}

static float muestra_humo(const Volumen* v, float x, float y, float z) {
    int nx = v->nx, ny = v->ny, nz = v->nz;
    float fx = clampf((x + 1) * 0.5f * nx - 0.5f, 0, nx - 1.001f);
    float fy = clampf((y + 1) * 0.5f * ny - 0.5f, 0, ny - 1.001f);
    float fz = clampf((z + 1) * 0.5f * nz - 0.5f, 0, nz - 1.001f);
    int i = (int)fx, j = (int)fy, k = (int)fz;
    float ax = fx - i, ay = fy - j, az = fz - k;
    const float* h = v->humo;
    float c00 = h[((size_t)k * ny + j) * nx + i] * (1 - ax) +
                h[((size_t)k * ny + j) * nx + i + 1] * ax;
    float c10 = h[((size_t)k * ny + j + 1) * nx + i] * (1 - ax) +
                h[((size_t)k * ny + j + 1) * nx + i + 1] * ax;
    float c01 = h[((size_t)(k + 1) * ny + j) * nx + i] * (1 - ax) +
                h[((size_t)(k + 1) * ny + j) * nx + i + 1] * ax;
    float c11 = h[((size_t)(k + 1) * ny + j + 1) * nx + i] * (1 - ax) +
                h[((size_t)(k + 1) * ny + j + 1) * nx + i + 1] * ax;
    return ((c00 * (1 - ay) + c10 * ay) * (1 - az) +
            (c01 * (1 - ay) + c11 * ay) * az);
}

void volumen_paso(Volumen* v, float dt) {
    if (!v || dt <= 0 || !isfinite(dt)) return;
    if (v->campo_sucio) volumen_actualizar_campo(v);
    int nx = v->nx, ny = v->ny, nz = v->nz;
    float hx = 2.0f / nx, hy = 2.0f / ny, hz = 2.0f / nz;
    float hmin = fminf(hx, fminf(hy, hz));
    /* difusion explicita del prototipo (coef. 0,01) con subpasos
       para que dt grande o rejilla fina no la hagan inestable */
    int nsub = (int)ceilf(0.01f * dt / (hmin * hmin) / 0.12f);
    if (nsub < 1) nsub = 1;
    if (nsub > 16) nsub = 16;
    float dts = dt / nsub;
    for (int sub = 0; sub < nsub; sub++) {
#pragma omp parallel for schedule(static)
        for (int iz = 0; iz < nz; iz++)
        for (int iy = 0; iy < ny; iy++)
        for (int ix = 0; ix < nx; ix++) {
            size_t idx = ((size_t)iz * ny + iy) * nx + ix;
            if (v->sdf[idx] < 0) { v->humo2[idx] = 0; continue; }
            float xb = ix - dts * v->vx[idx] / hx;
            float yb = iy - dts * v->vy[idx] / hy;
            float zb = iz - dts * v->vz[idx] / hz;
            int i0 = (int)floorf(xb), j0 = (int)floorf(yb),
                k0 = (int)floorf(zb);
            float fx = xb - i0, fy = yb - j0, fz = zb - k0;
            if (i0 < 0) { i0 = 0; fx = 0; }
            if (i0 > nx - 2) { i0 = nx - 2; fx = 1; }
            if (j0 < 0) { j0 = 0; fy = 0; }
            if (j0 > ny - 2) { j0 = ny - 2; fy = 1; }
            if (k0 < 0) { k0 = 0; fz = 0; }
            if (k0 > nz - 2) { k0 = nz - 2; fz = 1; }
            const float* h = v->humo;
            float c000 = h[((size_t)k0 * ny + j0) * nx + i0];
            float c100 = h[((size_t)k0 * ny + j0) * nx + i0 + 1];
            float c010 = h[((size_t)k0 * ny + j0 + 1) * nx + i0];
            float c110 = h[((size_t)k0 * ny + j0 + 1) * nx + i0 + 1];
            float c001 = h[((size_t)(k0 + 1) * ny + j0) * nx + i0];
            float c101 = h[((size_t)(k0 + 1) * ny + j0) * nx + i0 + 1];
            float c011 = h[((size_t)(k0 + 1) * ny + j0 + 1) * nx + i0];
            float c111 = h[((size_t)(k0 + 1) * ny + j0 + 1) * nx + i0 + 1];
            float adv = ((c000 * (1 - fx) + c100 * fx) * (1 - fy) +
                         (c010 * (1 - fx) + c110 * fx) * fy) * (1 - fz) +
                        ((c001 * (1 - fx) + c101 * fx) * (1 - fy) +
                         (c011 * (1 - fx) + c111 * fx) * fy) * fz;
            float lap = 0;
            if (ix > 0 && ix < nx - 1 && iy > 0 && iy < ny - 1 &&
                iz > 0 && iz < nz - 1)
                lap = (h[idx - 1] + h[idx + 1] - 2 * h[idx]) / (hx * hx) +
                      (h[idx - nx] + h[idx + nx] - 2 * h[idx]) / (hy * hy) +
                      (h[idx - (size_t)nx * ny] +
                       h[idx + (size_t)nx * ny] - 2 * h[idx]) / (hz * hz);
            float nuevo = adv + dts * 0.01f * lap;
            v->humo2[idx] = nuevo > 0 ? nuevo : 0;
        }
        float* tmp = v->humo; v->humo = v->humo2; v->humo2 = tmp;
    }
}

void volumen_velocidad(Volumen* v, float x, float y, float z,
                       float* vx, float* vy, float* vz,
                       float* presion, float* sdf) {
    float out[OUT3] = {1, 0, 0, 0};
    float sd = 1e9f;
    if (v) sd = eval_punto(v, x, y, z, out);
    if (vx) *vx = out[0];
    if (vy) *vy = out[1];
    if (vz) *vz = out[2];
    if (presion) *presion = out[3];
    if (sdf) *sdf = sd;
}
float volumen_sdf(Volumen* v, float x, float y, float z) {
    if (!v || v->nobs == 0) return 1e9f;
    float smin = 1e9f;
    for (int i = 0; i < v->nobs; i++) {
        float lx, ly, lz;
        float sd = obs_sdf(&v->obs[i], x, y, z, &lx, &ly, &lz);
        if (sd < smin) smin = sd;
    }
    return smin;
}
float volumen_humo(Volumen* v, float x, float y, float z) {
    return v ? muestra_humo(v, x, y, z) : 0.0f;
}
void volumen_campo_lote(Volumen* v, const float* xs, const float* ys,
                        const float* zs, int n, float* vx, float* vy,
                        float* vz, float* presion, float* sdf) {
    if (!v || !xs || !ys || !zs || n <= 0) return;
#pragma omp parallel for schedule(static)
    for (int i = 0; i < n; i++) {
        float out[OUT3];
        float sd = eval_punto(v, xs[i], ys[i], zs[i], out);
        if (vx) vx[i] = out[0];
        if (vy) vy[i] = out[1];
        if (vz) vz[i] = out[2];
        if (presion) presion[i] = out[3];
        if (sdf) sdf[i] = sd;
    }
}
void volumen_humo_lote(Volumen* v, const float* xs, const float* ys,
                       const float* zs, int n, float* humo) {
    if (!v || !xs || !ys || !zs || !humo || n <= 0) return;
#pragma omp parallel for schedule(static)
    for (int i = 0; i < n; i++)
        humo[i] = muestra_humo(v, xs[i], ys[i], zs[i]);
}
void volumen_render_corte_rgba(Volumen* v, unsigned char* rgba,
                               int ancho, int alto, int eje,
                               float posicion) {
    if (!v || !rgba || ancho <= 0 || alto <= 0) return;
    for (int fila = 0; fila < alto; fila++)
    for (int col = 0; col < ancho; col++) {
        float u = -1 + 2.0f * (col + 0.5f) / ancho;
        float w = 1 - 2.0f * (fila + 0.5f) / alto;
        float x, y, z;
        if (eje == 1) { x = u; y = posicion; z = -w; }
        else if (eje == 2) { x = posicion; y = w; z = u; }
        else { x = u; y = w; z = posicion; }
        unsigned char* px = rgba + ((size_t)fila * ancho + col) * 4;
        if (volumen_sdf(v, x, y, z) < 0 || y < -1.0f) {
            px[0] = 90; px[1] = 90; px[2] = 100; px[3] = 255;
            continue;
        }
        float h = muestra_humo(v, x, y, z);
        float c = clampf(h * 3.0f, 0.0f, 1.0f);
        px[0] = (unsigned char)(20 + 235 * c);
        px[1] = (unsigned char)(30 + 180 * c * c);
        px[2] = (unsigned char)(60 + 120 * c * c * c);
        px[3] = 255;
    }
}
