#include "../include/mundo.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
static double ahora(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(void){
    Mundo* m=mundo_crear("weights/hexa_weights_7d.bin",8,8,2.0f);
    FluidoObstaculoVel obs[6];
    float pos[6][2]={{3,3},{6,5},{9,9},{12,4},{5,12},{13,13}};
    for(int i=0;i<6;i++){obs[i].cx=pos[i][0];obs[i].cy=pos[i][1];obs[i].radius=0.35f;obs[i].vx=0;obs[i].vy=0;}
    mundo_obstaculos_vel(m,obs,6);
    unsigned char* rgba=malloc(512*512*4);
    double t0=ahora(); int activos=0;
    for(int f=0;f<600;f++){
        float jx=2.0f+12.0f*f/599.0f, jy=2.0f+12.0f*f/599.0f;
        mundo_paso(m,1.0f/60.0f,jx,jy,4.5f);
        mundo_emitir(m,jx-1.5f,jy,0.25f,0.8f);
        activos=mundo_parches_activos(m);
        if((f+1)%200==0){
            mundo_render_rgba(m,rgba,512,512);
            char nombre[64]; snprintf(nombre,64,"mundo_%03d.ppm",f+1);
            FILE* out=fopen(nombre,"wb"); fprintf(out,"P6\n512 512\n255\n");
            for(int i=0;i<512*512;i++) fwrite(&rgba[i*4],1,3,out);
            fclose(out);
        }
    }
    double dt=ahora()-t0;
    printf("mundo 8x8 parches (16x16 unidades): 600 fotogramas, %.2f ms/fotograma, parches activos=%d de 64\n",
           dt/600*1000,activos);
    free(rgba); mundo_destruir(m); return 0;
}
