#include "../include/capas.h"
#include <stdlib.h>
#include <math.h>
struct Capas{int n;float altura;Mundo** capas;long fotograma;
    unsigned char* tmp;int tmp_cap;}; /* buffer de render reutilizado */
Capas* capas_crear(const char* pesos,int px,int py,float tam,int n,float altura){
    if(!pesos||px<=0||py<=0||tam<=0.0f||n<=0||altura<=0.0f)return NULL;
    Capas* c=calloc(1,sizeof(Capas));
    if(!c)return NULL;
    c->n=n;c->altura=altura;
    c->capas=calloc(n,sizeof(Mundo*));
    if(!c->capas){free(c);return NULL;}
    for(int i=0;i<n;i++){c->capas[i]=mundo_crear(pesos,px,py,tam);
        if(!c->capas[i]){capas_destruir(c);return NULL;}
        mundo_presupuesto(c->capas[i],3);}
    return c;
}
void capas_destruir(Capas* c){if(!c)return;
    for(int i=0;i<c->n;i++)mundo_destruir(c->capas[i]);
    free(c->capas);free(c->tmp);free(c);}
void capas_obstaculos_vel(Capas* c,int capa,const FluidoObstaculoVel* obs,int n){
    if(c&&capa>=0&&capa<c->n)mundo_obstaculos_vel(c->capas[capa],obs,n);}
void capas_obstaculos_rect(Capas* c,int capa,const FluidoObstaculoRect* obs,int n){
    if(c&&capa>=0&&capa<c->n)mundo_obstaculos_rect(c->capas[capa],obs,n);}
void capas_obstaculos_ex(Capas* c,int capa,const FluidoObstaculoEx* obs,int n){
    if(c&&capa>=0&&capa<c->n)mundo_obstaculos_ex(c->capas[capa],obs,n);}
static int capa_de(Capas* c,float z){int i=(int)floorf(z/c->altura);
    if(i<0)i=0;
    if(i>c->n-1)i=c->n-1;
    return i;}
void capas_emitir(Capas* c,float x,float y,float z,float radio,float cantidad){
    if(c)mundo_emitir(c->capas[capa_de(c,z)],x,y,radio,cantidad);}
void capas_emitir_por_segundo(Capas* c,float x,float y,float z,float radio,
                              float cantidad_por_segundo,float dt){
    if(dt>0.0f)capas_emitir(c,x,y,z,radio,cantidad_por_segundo*dt);}
void capas_paso(Capas* c,float dt,float jx,float jy,float radio){
    if(!c)return;
    c->fotograma++;
    for(int i=0;i<c->n;i++){
        int cadencia=i+1; /* capas altas, mas lentas */
        if(c->fotograma%cadencia==0)
            mundo_paso(c->capas[i],dt*cadencia,jx,jy,radio);
    }
    /* Flotacion y mezcla vertical: muestreo grueso sobre el radio activo */
    for(int i=0;i<c->n-1;i++)
      for(float x=jx-radio;x<jx+radio;x+=0.5f)
       for(float y=jy-radio;y<jy+radio;y+=0.5f){
        float h=mundo_humo(c->capas[i],x,y);
        if(h>0.01f)mundo_emitir(c->capas[i+1],x,y,0.35f,h*0.02f*dt*60.0f);
        float h2=mundo_humo(c->capas[i+1],x,y);
        if(h2>0.01f)mundo_emitir(c->capas[i],x,y,0.35f,h2*0.005f*dt*60.0f);
       }
}
float capas_humo(Capas* c,float x,float y,float z){
    return c?mundo_humo(c->capas[capa_de(c,z)],x,y):0.0f;}
void capas_render_rgba(Capas* c,unsigned char* rgba,int ancho,int alto){
    if(!c||!rgba||ancho<2||alto<2)return;
    /* Composicion cenital: suma de capas con tinte por altura.
       Buffer temporal reutilizado (antes malloc por fotograma). */
    mundo_render_rgba(c->capas[0],rgba,ancho,alto);
    if(c->n<2)return;
    if(c->tmp_cap<ancho*alto*4){
        unsigned char* nt=realloc(c->tmp,(size_t)ancho*alto*4);
        if(!nt)return;
        c->tmp=nt;c->tmp_cap=ancho*alto*4;
    }
    unsigned char* tmp=c->tmp;
    for(int i=1;i<c->n;i++){
        mundo_render_rgba(c->capas[i],tmp,ancho,alto);
        for(int p=0;p<ancho*alto;p++){
            int r=rgba[p*4]+tmp[p*4]/2, g=rgba[p*4+1]+tmp[p*4+1]/2,
                b=rgba[p*4+2]+tmp[p*4+2]/3;
            rgba[p*4]=r>255?255:r; rgba[p*4+1]=g>255?255:g;
            rgba[p*4+2]=b>255?255:b;
        }
    }
}
