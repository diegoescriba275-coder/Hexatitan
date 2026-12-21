/* Inferencia int8 HexaBrain v3 QAT. Autor: Didac (2026-12-21). */
#include "hexa_int8.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

static int leer(FILE* f, void* p, size_t n){ return fread(p,1,n,f)==n; }
int hexa_int8_cargar(HexaInt8* m, const char* ruta){
    FILE* f = fopen(ruta, "rb");
    if (!f) return -1;
    uint32_t cab[6];
    int ok = leer(f, cab, sizeof cab)
        && memcmp(cab, "HXQ8", 4)==0 && cab[1]==1 && cab[2]==HXQ8_IN
        && cab[3]==HXQ8_H && cab[4]==HXQ8_E && cab[5]==HXQ8_R;
    if (ok) ok = leer(f, m->gate_q, sizeof m->gate_q)
        && leer(f, m->gate_esc, sizeof m->gate_esc)
        && leer(f, m->gate_b, sizeof m->gate_b);
    for (int e=0; ok && e<HXQ8_E; e++){
        int8_t t1[HXQ8_H][HXQ8_IN], ta[HXQ8_R][HXQ8_H], tb[HXQ8_H][HXQ8_R];
        ok = leer(f, t1, sizeof t1)
          && leer(f, m->fc1_esc[e], sizeof m->fc1_esc[e])
          && leer(f, m->fc1_b[e], sizeof m->fc1_b[e])
          && leer(f, ta, sizeof ta)
          && leer(f, m->a2_esc[e], sizeof m->a2_esc[e])
          && leer(f, tb, sizeof tb)
          && leer(f, m->b2_esc[e], sizeof m->b2_esc[e])
          && leer(f, m->b2_b[e], sizeof m->b2_b[e])
          && leer(f, m->fc3_q[e], sizeof m->fc3_q[e])
          && leer(f, m->fc3_esc[e], sizeof m->fc3_esc[e])
          && leer(f, m->fc3_b[e], sizeof m->fc3_b[e]);
        if (!ok) break;
        for (int j=0;j<HXQ8_H;j++) for (int i=0;i<HXQ8_IN;i++)
            m->fc1_q[e][i][j] = t1[j][i];
        for (int r=0;r<HXQ8_R;r++) for (int j=0;j<HXQ8_H;j++)
            m->a2_q[e][j][r] = ta[r][j];
        for (int j=0;j<HXQ8_H;j++) for (int r=0;r<HXQ8_R;r++)
            m->b2_q[e][r][j] = tb[j][r];
    }
    fclose(f);
    return ok ? 0 : -1;
}

/* factor = 127/rango; redondeo al mas cercano sin libm */
static int8_t cuant(float x, float factor){
    float q = x * factor;
    int v = (int)(q + (q >= 0.0f ? 0.5f : -0.5f));
    if (v > 127) v = 127; else if (v < -127) v = -127;
    return (int8_t)v;
}
static float tanh_r(float x){
    if (x > 3.0f) x = 3.0f; else if (x < -3.0f) x = -3.0f;
    return x * (27.0f + x*x) / (27.0f + 9.0f*x*x);
}
/* pre = acc * esc_in * esc_w + sesgo; acc int32 de int8 x int8 */
static float capa_pre(const int8_t* qin, const int8_t* qw, int n,
                      float esc_in, float esc_w, float sesgo){
    int32_t a0=0,a1=0,a2=0,a3=0; int i=0;
    for (;i+4<=n;i+=4){
        a0 += (int32_t)qin[i]   * (int32_t)qw[i];
        a1 += (int32_t)qin[i+1] * (int32_t)qw[i+1];
        a2 += (int32_t)qin[i+2] * (int32_t)qw[i+2];
        a3 += (int32_t)qin[i+3] * (int32_t)qw[i+3];
    }
    for (;i<n;i++) a0 += (int32_t)qin[i] * (int32_t)qw[i];
    return (float)(a0+a1+a2+a3) * esc_in * esc_w + sesgo;
}

static void axpy_q(int32_t* restrict acc, const int8_t* restrict wt,
                   int qin, int nout){
    for (int j=0;j<nout;j++) acc[j] += qin * (int32_t)wt[j];
}
void hexa_int8_eco(const HexaInt8* m, const float* entradas,
                   float* salidas, int n){
    const float esc_x = 2.0f/127.0f, esc_pre = 8.0f/127.0f,
                esc_h = 1.0f/127.0f;
#pragma omp parallel for schedule(static) if(n >= 256)
    for (int p=0;p<n;p++){
        const float* in = entradas + (size_t)p*HXQ8_IN;
        int8_t qx[HXQ8_IN];
        for (int i=0;i<HXQ8_IN;i++) qx[i] = cuant(in[i], 63.5f);
        int e = 0; float mejor = -1e30f;
        for (int k=0;k<HXQ8_E;k++){
            float logit = capa_pre(qx, m->gate_q[k], HXQ8_IN,
                                   esc_x, m->gate_esc[k], m->gate_b[k]);
            if (logit > mejor){ mejor = logit; e = k; }
        }
        int8_t h1[HXQ8_H], tmp[HXQ8_R], h2[HXQ8_H];
        int32_t acc[HXQ8_H];
        for (int j=0;j<HXQ8_H;j++) acc[j]=0;
        for (int i=0;i<HXQ8_IN;i++) axpy_q(acc, m->fc1_q[e][i], qx[i], HXQ8_H);
        for (int j=0;j<HXQ8_H;j++){
            float pre = (float)acc[j]*esc_x*m->fc1_esc[e][j] + m->fc1_b[e][j];
            h1[j] = cuant(tanh_r(cuant(pre, 15.875f) * esc_pre), 127.0f);
        }
        int32_t accr[HXQ8_R];
        for (int r=0;r<HXQ8_R;r++) accr[r]=0;
        for (int j=0;j<HXQ8_H;j++) axpy_q(accr, m->a2_q[e][j], h1[j], HXQ8_R);
        for (int r=0;r<HXQ8_R;r++)
            tmp[r] = cuant((float)accr[r]*esc_h*m->a2_esc[e][r], 15.875f);
        for (int j=0;j<HXQ8_H;j++) acc[j]=0;
        for (int r=0;r<HXQ8_R;r++) axpy_q(acc, m->b2_q[e][r], tmp[r], HXQ8_H);
        for (int j=0;j<HXQ8_H;j++){
            float pre = (float)acc[j]*esc_pre*m->b2_esc[e][j] + m->b2_b[e][j];
            h2[j] = cuant(tanh_r(cuant(pre, 15.875f) * esc_pre), 127.0f);
        }
        float* out = salidas + (size_t)p*3;
        for (int k=0;k<3;k++)
            out[k] = capa_pre(h2, m->fc3_q[e][k], HXQ8_H,
                              esc_h, m->fc3_esc[e][k], m->fc3_b[e][k]);
    }
}
