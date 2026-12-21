#include "../include/fluido.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
static double now_s(void){struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);return ts.tv_sec+1e-9*ts.tv_nsec;}
int main(void){
    Fluido* f=fluido_crear("weights/hexa_weights_7d.bin",64);
    if(!f){printf("sin pesos\n");return 1;}
    int NP=4096;
    float *px=malloc(NP*4),*py=malloc(NP*4);
    srand(1);
    for(int i=0;i<NP;i++){px[i]=-1+2.0f*rand()/RAND_MAX;py[i]=-1+2.0f*rand()/RAND_MAX;}
    unsigned char* rgba=malloc(256*256*4);
    long pen=0;
    double t0=now_s();
    for(int s=0;s<600;s++){
        float t=s/60.0f;
        FluidoObstaculo obs[2]={{0.25f*sinf(0.5f*t),0.25f*cosf(0.5f*t),0.2f},
                                {-0.45f+0.15f*sinf(0.3f*t),-0.45f,0.14f}};
        fluido_obstaculos(f,obs,2);
        fluido_emitir(f,-0.85f,0.0f,0.12f,0.25f);
        fluido_paso(f,1.0f/60.0f);
        fluido_particulas(f,px,py,NP,1.0f/60.0f);
        for(int i=0;i<NP;i++)for(int o=0;o<2;o++){
            float dx=px[i]-obs[o].cx,dy=py[i]-obs[o].cy;
            if(sqrtf(dx*dx+dy*dy)<obs[o].radius-1e-6f)pen++;
        }
        if(s%100==99){
            fluido_render_rgba(f,rgba,256,256);
            char nombre[64]; snprintf(nombre,sizeof nombre,"frame_%03d.ppm",s+1);
            FILE* out=fopen(nombre,"wb");
            fprintf(out,"P6\n256 256\n255\n");
            for(int k=0;k<256*256;k++)fwrite(&rgba[k*4],1,3,out);
            fclose(out);
        }
    }
    double total=now_s()-t0;
    printf("600 fotogramas rejilla64 + %d particulas: %.2fs, %.2f ms/fotograma, penetraciones=%ld\n",
           NP,total,total*1000.0/600,pen);
    fluido_destruir(f);
    return 0;
}
