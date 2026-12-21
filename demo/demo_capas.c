#include "capas.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
int main(void){
 Capas*c=capas_crear("weights/hexa_weights_7d.bin",8,8,2.0f,4,1.5f);
 FluidoObstaculoVel o[2]={{5,5,.4f,0,0},{9,9,.5f,0,0}};
 for(int i=0;i<3;i++)capas_obstaculos_vel(c,i,o,2);
 struct timespec a,b;clock_gettime(CLOCK_MONOTONIC,&a);
 for(int f=0;f<600;f++){
  float t=f/599.0f,jx=2+12*t,jy=2+12*t;
  capas_emitir(c,jx-0.5f,jy,0.5f,0.4f,2.0f); /* incendio a ras de suelo */
  capas_paso(c,1.0f/60,jx,jy,4.5f);
 }
 clock_gettime(CLOCK_MONOTONIC,&b);
 double ms=((b.tv_sec-a.tv_sec)*1e3+(b.tv_nsec-a.tv_nsec)/1e6)/600;
 printf("2.5D 4 capas: %.2f ms/fotograma; humo z=0.5 %.3f z=5 %.3f\n",ms,
  capas_humo(c,13,14,0.5f),capas_humo(c,13,14,5.0f));
 int W=512;unsigned char*rgba=malloc(W*W*4);
 capas_render_rgba(c,rgba,W,W);
 FILE*f=fopen("demo_capas.ppm","wb");fprintf(f,"P6\n%d %d\n255\n",W,W);
 for(int p=0;p<W*W;p++)fwrite(rgba+p*4,1,3,f);
 fclose(f);free(rgba);capas_destruir(c);return 0;}
