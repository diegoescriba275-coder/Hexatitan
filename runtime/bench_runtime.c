/* Bench del runtime: ms por ronda segun agentes e hilos, y coste
   de fijar escena (campo int8 cacheado). Autor: Didac (2026-12-21).
   Uso: OMP_NUM_THREADS=n ./bench_runtime [pesos] */
#define _POSIX_C_SOURCE 199309L
#include "hexatitan_runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static double ahora(void){struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec+t.tv_nsec*1e-9;}
static int cmp(const void* a,const void* b){
    double d=*(const double*)a-*(const double*)b;
    return d<0?-1:d>0?1:0;}
int main(int argc,char** argv){
    const char* pesos=argc>1?argv[1]:"../weights/hexa_qat_int8_hxq8.bin";
    RtObstaculo obs[2]={{-0.15f,0.05f,0.16f,0.28f,0.25f,0,0,1},
                        {0.35f,-0.15f,0.18f,0.18f,0,0,0,0}};
    int err=0;
    RtConfig cfg=rt_config_defecto(64);
    HexaRuntime* rt=rt_crear(pesos,&cfg,&err);
    if(!rt){fprintf(stderr,"no crea err=%d\n",err);return 1;}
    /* Coste de fijar escena: mediana de 50. */
    double te[50];
    for(int r=0;r<50;r++){
        double t0=ahora(); rt_fijar_escena(rt,obs,2,200,0.7f);
        te[r]=(ahora()-t0)*1e3;
    }
    qsort(te,50,8,cmp);
    printf("fijar_escena campo int8 64x64 mediana %.3f ms min %.3f\n",te[25],te[0]);
    int ns[4]={1,8,32,64};
    float* acc=malloc(64*2*4);
    volatile float suma=0;
    for(int s=0;s<4;s++){
        int n=ns[s];
        for(int i=0;i<n;i++)
            rt_agente_fijar(rt,i,-0.85f,-0.8f+1.6f*(n>1?(float)i/(n-1):0.5f),
                            0.85f,0.8f-1.6f*(n>1?(float)i/(n-1):0.5f),
                            1000+i);
        for(int r=0;r<20;r++)rt_decidir(rt,acc);
        int reps=n<=8?2000:(n<=32?500:250);
        double* tr=malloc(reps*8);
        for(int r=0;r<reps;r++){
            double t0=ahora(); rt_decidir(rt,acc);
            tr[r]=(ahora()-t0)*1e3; suma+=acc[r%n*2];
        }
        qsort(tr,reps,8,cmp);
        printf("agentes %2d ronda mediana %.4f ms  por agente %.4f ms"
               "  (min %.4f p25 %.4f p75 %.4f)\n",
               n,tr[reps/2],tr[reps/2]/n,tr[0],tr[reps/4],tr[3*reps/4]);
        free(tr);
        /* Desactivar no existe: recrear para el siguiente tamano
           solo si baja; aqui sube, los ya activos siguen. */
    }
    printf("(suma %.2f, VM compartida)\n",suma);
    free(acc); rt_destruir(rt);
    return 0;
}
