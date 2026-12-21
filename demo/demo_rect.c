#include "../include/fluido.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
static double now_s(void){struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);return ts.tv_sec+1e-9*ts.tv_nsec;}
/* Demo 0.10: edificio rectangular + placa + circulo movil, rejilla 128
   (configuracion de calidad PC). Cuenta penetraciones de particulas
   en el rectangulo con su SDF exacta. */
int main(int argc,char**argv){
    int G=argc>1?atoi(argv[1]):128;
    Fluido* f=fluido_crear("weights/hexa_weights_7d.bin",G);
    if(!f){printf("sin pesos\n");return 1;}
    int NP=4096;
    float *px=malloc(NP*4),*py=malloc(NP*4);
    srand(1);
    for(int i=0;i<NP;i++){px[i]=-1+2.0f*rand()/RAND_MAX;py[i]=-1+2.0f*rand()/RAND_MAX;}
    unsigned char* rgba=malloc(512*512*4);
    long pen=0;
    double t0=now_s();
    for(int s=0;s<600;s++){
        float t=s/60.0f;
        FluidoObstaculoEx obs[3]={
            {-0.05f,-0.05f,0.18f,0.30f,0.0f,0.0f,0.0f,1},        /* edificio */
            {0.45f,0.45f,0.28f,0.045f,-0.3f,0.0f,0.0f,1},       /* placa girada */
            {0.35f+0.2f*sinf(0.6f*t),-0.55f,0.14f,0.14f,0.0f,
             0.12f*cosf(0.6f*t),0.0f,0}};                       /* circulo movil */
        fluido_obstaculos_ex(f,obs,3);
        fluido_reynolds(f,150.0f);
        fluido_emitir(f,-0.85f,0.0f,0.14f,0.35f);
        fluido_emitir(f,-0.85f,0.55f,0.10f,0.2f);
        fluido_paso(f,1.0f/60.0f);
        fluido_particulas(f,px,py,NP,1.0f/60.0f);
        for(int i=0;i<NP;i++){
            float lx=fabsf(px[i]-obs[0].cx), ly=fabsf(py[i]-obs[0].cy);
            if(lx<obs[0].ax-1e-6f && ly<obs[0].ay-1e-6f) pen++;
        }
        if(s==599){
            fluido_render_rgba(f,rgba,512,512);
            FILE* out=fopen("demo_rect.ppm","wb");
            fprintf(out,"P6\n512 512\n255\n");
            for(int k=0;k<512*512;k++)fwrite(&rgba[k*4],1,3,out);
            fclose(out);
        }
    }
    double total=now_s()-t0;
    printf("demo rect rejilla %d, 600 fotogramas + %d particulas: %.2f ms/fotograma, penetraciones edificio=%ld\n",
           G,NP,total*1000.0/600,pen);
    fluido_destruir(f);
    return pen?2:0;
}
