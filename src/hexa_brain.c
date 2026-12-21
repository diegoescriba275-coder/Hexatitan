#include "hexa_brain.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#if defined(_OPENMP)
#include <omp.h>
#endif
#if defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>
#define HEXA_USE_NEON 1
#elif defined(__SSE__)
#include <xmmintrin.h>
#define HEXA_USE_SSE 1
#endif
#if defined(_WIN32)
#include <malloc.h>
#endif

static float clampf(float v, float lo, float hi){ return v<lo?lo:(v>hi?hi:v); }
#if !defined(HEXA_USE_SSE) && !defined(HEXA_USE_NEON)
static float fast_tanh_scalar(float x){
    if (x < -3.0f) return -1.0f;
    if (x >  3.0f) return  1.0f;
    float x2 = x*x;
    return x*(27.0f+x2)/(27.0f+9.0f*x2);
}
#endif
#if defined(HEXA_USE_NEON)
static float32x4_t fast_tanh_neon(float32x4_t x){
    x = vmaxq_f32(vdupq_n_f32(-3.0f), vminq_f32(vdupq_n_f32(3.0f), x));
    float32x4_t x2 = vmulq_f32(x,x);
    float32x4_t num = vmulq_f32(x, vaddq_f32(vdupq_n_f32(27.0f), x2));
    float32x4_t den = vfmaq_f32(vdupq_n_f32(27.0f), vdupq_n_f32(9.0f), x2);
    float32x4_t rec = vrecpeq_f32(den);
    rec = vmulq_f32(vrecpsq_f32(den, rec), rec);
    return vmulq_f32(num, rec);
}
#elif defined(HEXA_USE_SSE)
static __m128 fast_tanh_sse(__m128 x){
    x = _mm_max_ps(_mm_set1_ps(-3.0f), _mm_min_ps(_mm_set1_ps(3.0f), x));
    __m128 x2 = _mm_mul_ps(x,x);
    __m128 num = _mm_mul_ps(x, _mm_add_ps(_mm_set1_ps(27.0f), x2));
    __m128 den = _mm_add_ps(_mm_set1_ps(27.0f), _mm_mul_ps(_mm_set1_ps(9.0f), x2));
    return _mm_div_ps(num, den);
}
#endif

HexaBrainModel* hexa_brain_create(void){
    void* ptr = NULL;
#if defined(_WIN32)
    ptr = _aligned_malloc(sizeof(HexaBrainModel), 16);
#else
    if (posix_memalign(&ptr, 16, sizeof(HexaBrainModel)) != 0) ptr = NULL;
#endif
    if (ptr){ memset(ptr, 0, sizeof(HexaBrainModel));
              ((HexaBrainModel*)ptr)->input_dim = HEXA_INPUT_DIM; }
    return (HexaBrainModel*)ptr;
}
void hexa_brain_destroy(HexaBrainModel* m){
    if (!m) return;
    free(m->lr_a1); free(m->lr_b1); free(m->lr_a2); free(m->lr_b2);
#if defined(_WIN32)
    _aligned_free(m);
#else
    free(m);
#endif
}

/* Formato factorizado HXLR (little-endian, como el formato denso):
   v1 (0.9): cabecera 5 uint32 (magic, version=1, rank1, rank2,
   n_floats), red de 7 entradas.
   v2 (0.10): cabecera 6 uint32 (magic, version=2, rank1, rank2,
   n_floats, input_dim), input_dim=11 (tipo, ax, ay, angulo).
   v3 (0.11): igual con version=3 e input_dim=13 (+ lx, ly).
   Despues, floats en el mismo orden que el formato denso, sustituyendo
   w1 por A1[input_dim][rank1]+B1[rank1][64] por experto si rank1>0, y
   w2 por A2[64][rank2]+B2[rank2][64] por experto si rank2>0. */
static int load_lowrank(HexaBrainModel* m, FILE* f, long fsize){
    unsigned int hdr[6] = {0,0,0,0,0,0};
    rewind(f);
    if (fread(hdr, 4, 5, f) != 5) return -2;
    int input_dim = HEXA_INPUT_DIM;
    long hdr_bytes = 20;
    if (hdr[1] == 2 || hdr[1] == 3){
        if (fread(&hdr[5], 4, 1, f) != 1) return -2;
        input_dim = (int)hdr[5];
        hdr_bytes = 24;
        if (input_dim != HEXA_INPUT_DIM && input_dim != HEXA_INPUT_DIM_V2
            && input_dim != HEXA_INPUT_DIM_V3)
            return -2;
    } else if (hdr[1] != 1) return -2;
    int rank1 = (int)hdr[2], rank2 = (int)hdr[3];
    if (rank1 < 0 || rank1 > input_dim) return -2;
    if (rank2 < 0 || rank2 >= HEXA_HIDDEN_DIM) return -2;
    long n = input_dim*6 + 6 + 6*64 + 6*64 + 6*192 + 18;
    n += rank1 ? 6*(input_dim*rank1 + rank1*64) : 6*input_dim*64;
    n += rank2 ? 6*(64*rank2 + rank2*64) : 6*64*64;
    if ((long)hdr[4] != n || fsize != hdr_bytes + 4*n) return -2;
    float* buf = malloc(n * sizeof(float));
    if (!buf) return -1;
    if (fread(buf, sizeof(float), n, f) != (size_t)n){ free(buf); return -2; }
    float *a1=NULL, *b1=NULL, *a2=NULL, *b2=NULL;
    if (rank1){
        a1 = malloc(6*input_dim*rank1*4); b1 = malloc(6*rank1*64*4);
        if (!a1 || !b1){ free(a1); free(b1); free(buf); return -1; }
    }
    if (rank2){
        a2 = malloc(6*64*rank2*4); b2 = malloc(6*rank2*64*4);
        if (!a2 || !b2){ free(a1); free(b1); free(a2); free(b2); free(buf); return -1; }
    }
    const float* s = buf;
    memset(m->gate_w, 0, sizeof(m->gate_w));
    memcpy(m->gate_w, s, input_dim*6*4); s += input_dim*6;
    memcpy(m->gate_b, s, sizeof(m->gate_b)); s += sizeof(m->gate_b)/4;
    if (rank1){
        for (int e = 0; e < 6; e++){
            memcpy(a1 + e*input_dim*rank1, s, input_dim*rank1*4); s += input_dim*rank1;
            memcpy(b1 + e*rank1*64, s, rank1*64*4); s += rank1*64;
        }
    } else {
        memset(m->w1, 0, sizeof(m->w1));
        for (int e = 0; e < 6; e++){
            memcpy(m->w1[e], s, input_dim*64*4); s += input_dim*64;
        }
    }
    memcpy(m->b1, s, sizeof(m->b1)); s += sizeof(m->b1)/4;
    if (rank2){
        for (int e = 0; e < 6; e++){
            memcpy(a2 + e*64*rank2, s, 64*rank2*4); s += 64*rank2;
            memcpy(b2 + e*rank2*64, s, rank2*64*4); s += rank2*64;
        }
    } else { memcpy(m->w2, s, sizeof(m->w2)); s += sizeof(m->w2)/4; }
    memcpy(m->b2, s, sizeof(m->b2)); s += sizeof(m->b2)/4;
    memcpy(m->w3, s, sizeof(m->w3)); s += sizeof(m->w3)/4;
    memcpy(m->b3, s, sizeof(m->b3));
    free(buf);
    free(m->lr_a1); free(m->lr_b1); free(m->lr_a2); free(m->lr_b2);
    m->lr_a1 = a1; m->lr_b1 = b1; m->lr_a2 = a2; m->lr_b2 = b2;
    m->rank1 = rank1; m->rank2 = rank2;
    m->input_dim = input_dim;
    m->is_loaded_from_disk = 1;
    return 0;
}
int hexa_brain_load(HexaBrainModel* m, const char* path){
    if (!m || !path) return -1;
    FILE* f = fopen(path, "rb");
    if (!f) return -1;
    /* Detectar formato factorizado por magic + tamano exacto; si no,
       formato denso historico de 29250 floats sin cabecera. */
    if (fseek(f, 0, SEEK_END) == 0){
        long fsize = ftell(f);
        char magic[4] = {0,0,0,0};
        rewind(f);
        if (fsize > 20 && fread(magic, 1, 4, f) == 4 &&
            memcmp(magic, "HXLR", 4) == 0){
            int rc = load_lowrank(m, f, fsize);
            fclose(f);
            return rc;
        }
        rewind(f);
    }
    /* No leer directo al struct: HEXA_ALIGN16 mete relleno tras gate_b y b3
       (sizeof=117024 frente a 117000 bytes de pesos) y desalinearia todo. */
    float* buf = malloc(HEXA_TOTAL_FLOATS * sizeof(float));
    if (!buf){ fclose(f); return -1; }
    size_t got = fread(buf, sizeof(float), HEXA_TOTAL_FLOATS, f);
    int extra = fgetc(f);
    fclose(f);
    if (got != HEXA_TOTAL_FLOATS || extra != EOF){ free(buf); return -2; }
    const float* s = buf;
    memset(m->gate_w, 0, sizeof(m->gate_w));
    memcpy(m->gate_w, s, HEXA_INPUT_DIM*6*4); s += HEXA_INPUT_DIM*6;
    memcpy(m->gate_b, s, sizeof(m->gate_b)); s += sizeof(m->gate_b)/4;
    memset(m->w1, 0, sizeof(m->w1));
    for (int e = 0; e < 6; e++){
        memcpy(m->w1[e], s, HEXA_INPUT_DIM*64*4); s += HEXA_INPUT_DIM*64;
    }
    memcpy(m->b1, s, sizeof(m->b1)); s += sizeof(m->b1)/4;
    memcpy(m->w2, s, sizeof(m->w2)); s += sizeof(m->w2)/4;
    memcpy(m->b2, s, sizeof(m->b2)); s += sizeof(m->b2)/4;
    memcpy(m->w3, s, sizeof(m->w3)); s += sizeof(m->w3)/4;
    memcpy(m->b3, s, sizeof(m->b3)); s += sizeof(m->b3)/4;
    free(buf);
    free(m->lr_a1); free(m->lr_b1); free(m->lr_a2); free(m->lr_b2);
    m->lr_a1 = m->lr_b1 = m->lr_a2 = m->lr_b2 = NULL;
    m->rank1 = m->rank2 = 0;
    m->input_dim = HEXA_INPUT_DIM;
    m->is_loaded_from_disk = 1;
    return 0;
}

/* h[64] += x * w[64] */
static void axpy64(float* h, const float* w, float x){
#if defined(HEXA_USE_SSE)
    __m128 xv = _mm_set1_ps(x);
    for (int j = 0; j < 64; j += 4){
        __m128 acc = _mm_loadu_ps(&h[j]);
        acc = _mm_add_ps(acc, _mm_mul_ps(xv, _mm_loadu_ps(&w[j])));
        _mm_storeu_ps(&h[j], acc);
    }
#elif defined(HEXA_USE_NEON)
    float32x4_t xv = vdupq_n_f32(x);
    for (int j = 0; j < 64; j += 4)
        vst1q_f32(&h[j], vfmaq_f32(vld1q_f32(&h[j]), xv, vld1q_f32(&w[j])));
#else
    for (int j = 0; j < 64; j++) h[j] += x * w[j];
#endif
}
static void tanh64(float* h){
#if defined(HEXA_USE_SSE)
    for (int j = 0; j < 64; j += 4)
        _mm_storeu_ps(&h[j], fast_tanh_sse(_mm_loadu_ps(&h[j])));
#elif defined(HEXA_USE_NEON)
    for (int j = 0; j < 64; j += 4)
        vst1q_f32(&h[j], fast_tanh_neon(vld1q_f32(&h[j])));
#else
    for (int j = 0; j < 64; j++) h[j] = fast_tanh_scalar(h[j]);
#endif
}
/* tmp[r] = sum_i x[i] * A[i*r+k]. Acumuladores en registros para
   r=8/16: con tmp en memoria la cadena store->load domina y el bajo
   rango salia mas lento que el denso (medido). */
static void proyecta(float* tmp, const float* A, const float* x, int n, int r){
#if defined(HEXA_USE_SSE)
    if (r == 16){
        __m128 t0=_mm_setzero_ps(), t1=_mm_setzero_ps(),
               t2=_mm_setzero_ps(), t3=_mm_setzero_ps();
        for (int i = 0; i < n; i++){
            const float* a = A + i*16; __m128 xv = _mm_set1_ps(x[i]);
            t0 = _mm_add_ps(t0, _mm_mul_ps(xv, _mm_loadu_ps(a)));
            t1 = _mm_add_ps(t1, _mm_mul_ps(xv, _mm_loadu_ps(a+4)));
            t2 = _mm_add_ps(t2, _mm_mul_ps(xv, _mm_loadu_ps(a+8)));
            t3 = _mm_add_ps(t3, _mm_mul_ps(xv, _mm_loadu_ps(a+12)));
        }
        _mm_storeu_ps(tmp, t0); _mm_storeu_ps(tmp+4, t1);
        _mm_storeu_ps(tmp+8, t2); _mm_storeu_ps(tmp+12, t3);
        return;
    }
    if (r == 8){
        __m128 t0=_mm_setzero_ps(), t1=_mm_setzero_ps();
        for (int i = 0; i < n; i++){
            const float* a = A + i*8; __m128 xv = _mm_set1_ps(x[i]);
            t0 = _mm_add_ps(t0, _mm_mul_ps(xv, _mm_loadu_ps(a)));
            t1 = _mm_add_ps(t1, _mm_mul_ps(xv, _mm_loadu_ps(a+4)));
        }
        _mm_storeu_ps(tmp, t0); _mm_storeu_ps(tmp+4, t1);
        return;
    }
#elif defined(HEXA_USE_NEON)
    if (r == 16 || r == 8){
        float32x4_t t[4] = {vdupq_n_f32(0),vdupq_n_f32(0),vdupq_n_f32(0),vdupq_n_f32(0)};
        int nv = r/4;
        for (int i = 0; i < n; i++){
            const float* a = A + i*r; float32x4_t xv = vdupq_n_f32(x[i]);
            for (int k = 0; k < nv; k++) t[k] = vfmaq_f32(t[k], xv, vld1q_f32(a+4*k));
        }
        for (int k = 0; k < nv; k++) vst1q_f32(tmp+4*k, t[k]);
        return;
    }
#endif
    for (int k = 0; k < r; k++) tmp[k] = 0.0f;
    for (int i = 0; i < n; i++){
        const float* a = A + i*r; float xi = x[i];
        for (int k = 0; k < r; k++) tmp[k] += xi * a[k];
    }
}

/* Un experto: pesos en layout [entrada][salida] */
static void expert_forward(const HexaBrainModel* m, int e, const float in[HEXA_INPUT_MAX], float out[3]){
    float h1[HEXA_HIDDEN_DIM], h2[HEXA_HIDDEN_DIM];
    for (int j = 0; j < HEXA_HIDDEN_DIM; j++) h1[j] = m->b1[e][j];
    if (m->rank1 > 0){
        int r = m->rank1; float tmp[16];
        proyecta(tmp, m->lr_a1 + e*m->input_dim*r, in, m->input_dim, r);
        const float* B = m->lr_b1 + e*r*64;
        for (int k = 0; k < r; k++) axpy64(h1, B + k*64, tmp[k]);
    } else {
        for (int i = 0; i < m->input_dim; i++)
            axpy64(h1, &m->w1[e][i*HEXA_HIDDEN_DIM], in[i]);
    }
    tanh64(h1);
    for (int j = 0; j < HEXA_HIDDEN_DIM; j++) h2[j] = m->b2[e][j];
    if (m->rank2 > 0){
        int r = m->rank2; float tmp[HEXA_HIDDEN_DIM];
        proyecta(tmp, m->lr_a2 + e*64*r, h1, HEXA_HIDDEN_DIM, r);
        const float* B = m->lr_b2 + e*r*64;
        for (int k = 0; k < r; k++) axpy64(h2, B + k*64, tmp[k]);
    } else {
        for (int i = 0; i < HEXA_HIDDEN_DIM; i++)
            axpy64(h2, &m->w2[e][i*HEXA_HIDDEN_DIM], h1[i]);
    }
    tanh64(h2);
    for (int k = 0; k < 3; k++) out[k] = m->b3[e][k];
    for (int i = 0; i < HEXA_HIDDEN_DIM; i++){
        const float* w = &m->w3[e][i*3];
        out[0] += h2[i]*w[0]; out[1] += h2[i]*w[1]; out[2] += h2[i]*w[2];
    }
}

static void infer_point(const HexaBrainModel* m, const float in[HEXA_INPUT_MAX], HexaMode mode, float out[3]){
    float logits[HEXA_NUM_EXPERTS];
    for (int e = 0; e < HEXA_NUM_EXPERTS; e++) logits[e] = m->gate_b[e];
    for (int i = 0; i < m->input_dim; i++)
        for (int e = 0; e < HEXA_NUM_EXPERTS; e++)
            logits[e] += in[i] * m->gate_w[i*HEXA_NUM_EXPERTS+e];
    if (mode == HEXA_MODE_ECO){
        int best = 0;
        for (int e = 1; e < HEXA_NUM_EXPERTS; e++) if (logits[e] > logits[best]) best = e;
        expert_forward(m, best, in, out);
        return;
    }
    float mx = logits[0];
    for (int e = 1; e < HEXA_NUM_EXPERTS; e++) if (logits[e] > mx) mx = logits[e];
    float sum = 0.0f, alpha[HEXA_NUM_EXPERTS];
    for (int e = 0; e < HEXA_NUM_EXPERTS; e++){ alpha[e] = expf(logits[e]-mx); sum += alpha[e]; }
    out[0] = out[1] = out[2] = 0.0f;
    for (int e = 0; e < HEXA_NUM_EXPERTS; e++){
        float a = alpha[e]/sum;
        if (a < 0.01f) continue;
        float o[3]; expert_forward(m, e, in, o);
        out[0] += a*o[0]; out[1] += a*o[1]; out[2] += a*o[2];
    }
}

void hexa_brain_infer_batch_ex(const HexaBrainModel* m,
    const float* x, const float* y, const float* sdf, const float* nx, const float* ny,
    const float* tipo, const float* ax, const float* ay, const float* angulo,
    const float* lx, const float* ly,
    float t, float re, HexaMode mode, float* ovx, float* ovy, float* op, int count){
    float st = sinf(2.0f*t), ren = (re-250.0f)/250.0f;
#pragma omp parallel for schedule(static) if(count >= 256)
    for (int i = 0; i < count; i++){
        float in[HEXA_INPUT_MAX] = { x[i], y[i], st, ren,
            clampf(sdf[i],-1.0f,1.0f), nx[i], ny[i],
            tipo ? tipo[i] : 0.0f,
            ax ? ax[i] : 0.2f,
            ay ? ay[i] : 0.2f,
            angulo ? angulo[i] : 0.0f,
            0.5f*(lx ? lx[i] : 0.0f),
            0.5f*(ly ? ly[i] : 0.0f) };
        float o[3]; infer_point(m, in, mode, o);
        ovx[i] = o[0]; ovy[i] = o[1]; op[i] = o[2];
    }
}
void hexa_brain_infer_batch_7d(const HexaBrainModel* m,
    const float* x, const float* y, const float* sdf, const float* nx, const float* ny,
    float t, float re, HexaMode mode, float* ovx, float* ovy, float* op, int count){
    hexa_brain_infer_batch_ex(m, x, y, sdf, nx, ny, NULL, NULL, NULL, NULL,
                              NULL, NULL, t, re, mode, ovx, ovy, op, count);
}

void hexa_brain_step_particles_7d(const HexaBrainModel* m,
    float* px, float* py, float* vx, float* vy, float* op, int count,
    float dt, float t, float re, HexaMode mode,
    const HexaCircleObstacle* obs, int obs_count,
    float min_clearance, float restitution){
    float st = sinf(2.0f*t), ren = (re-250.0f)/250.0f;
#pragma omp parallel for schedule(static) if(count >= 256)
    for (int i = 0; i < count; i++){
        float sdf = 1.0f, nx = 1.0f, ny = 0.0f;
        int nearest = -1; float best = 1e30f;
        for (int k = 0; k < obs_count; k++){
            float dx = px[i]-obs[k].cx, dy = py[i]-obs[k].cy;
            float d = sqrtf(dx*dx+dy*dy+1e-12f);
            float s = d - obs[k].radius;
            if (s < best){ best = s; nearest = k; sdf = s; nx = dx/d; ny = dy/d; }
        }
        float radio = nearest >= 0 ? obs[nearest].radius : 0.2f;
        float lx = nearest >= 0 ? px[i]-obs[nearest].cx : 0.0f;
        float ly = nearest >= 0 ? py[i]-obs[nearest].cy : 0.0f;
        float in[HEXA_INPUT_MAX] = { px[i], py[i], st, ren,
            clampf(sdf,-1.0f,1.0f), nx, ny, 0.0f, radio, radio, 0.0f,
            0.5f*lx, 0.5f*ly };
        float o[3]; infer_point(m, in, mode, o);
        vx[i] = o[0]; vy[i] = o[1]; if (op) op[i] = o[2];
        px[i] += o[0]*dt; py[i] += o[1]*dt;
        /* proyeccion dura: cero penetraciones (iterar: salir de un obstaculo
           puede meter en otro si se solapan) */
        for (int it = 0; it < 4; it++)
        for (int k = 0; k < obs_count; k++){
            float dx = px[i]-obs[k].cx, dy = py[i]-obs[k].cy;
            float d = sqrtf(dx*dx+dy*dy+1e-12f);
            float dmin = obs[k].radius + min_clearance;
            if (d < dmin){
                float ux = dx/d, uy = dy/d;
                px[i] = obs[k].cx + ux*dmin;
                py[i] = obs[k].cy + uy*dmin;
                float vn = vx[i]*ux + vy[i]*uy;
                if (vn < 0.0f){
                    vx[i] -= (1.0f+restitution)*vn*ux;
                    vy[i] -= (1.0f+restitution)*vn*uy;
                }
            }
        }
        (void)nearest;
    }
}
