#include "../include/mundo.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
typedef struct{float d;int idx;} ParDist;
static int cmp_par(const void* A,const void* B){float x=((const ParDist*)A)->d-((const ParDist*)B)->d;return (x>0)-(x<0);}
struct Mundo {
    char pesos[256]; int nx, ny; float tam;
    Fluido** parches; int* rejilla;
    FluidoObstaculoEx obs[64]; int nobs; int activos; int en_radio; int presupuesto; long fotograma;
    int* cand; float* dist; int* orden; char* simulado; void* pares;
};
Mundo* mundo_crear(const char* pesos,int nx,int ny,float tam){
    if(!pesos||nx<=0||ny<=0||tam<=0.0f)return NULL;
    Mundo* m=calloc(1,sizeof(Mundo));
    if(!m)return NULL;
    strncpy(m->pesos,pesos,255); m->nx=nx; m->ny=ny; m->tam=tam;
    m->parches=calloc(nx*ny,sizeof(Fluido*));
    m->rejilla=calloc(nx*ny,sizeof(int)); m->presupuesto=8;
    m->cand=malloc(nx*ny*sizeof(int)); m->dist=malloc(nx*ny*sizeof(float));
    m->orden=malloc(nx*ny*sizeof(int)); m->simulado=calloc(nx*ny,1);
    m->pares=malloc(nx*ny*8);
    if(!m->parches||!m->rejilla||!m->cand||!m->dist||!m->orden
       ||!m->simulado||!m->pares){mundo_destruir(m);return NULL;}
    return m;
}
void mundo_destruir(Mundo* m){
    if(!m)return;
    for(int i=0;i<m->nx*m->ny;i++) fluido_destruir(m->parches[i]);
    free(m->parches);free(m->rejilla);free(m->cand);free(m->dist);free(m->orden);free(m->simulado);free(m->pares);free(m);
}
void mundo_obstaculos_ex(Mundo* m,const FluidoObstaculoEx* obs,int n){
    if(!m||!obs){if(m)m->nobs=0;return;}
    if(n>64)n=64;
    if(n<0)n=0;
    m->nobs=n; memcpy(m->obs,obs,n*sizeof(FluidoObstaculoEx));
}
void mundo_obstaculos_vel(Mundo* m,const FluidoObstaculoVel* obs,int n){
    if(!m||!obs){if(m)m->nobs=0;return;}
    if(n>64)n=64;
    if(n<0)n=0;
    m->nobs=n;
    for(int i=0;i<n;i++){m->obs[i].cx=obs[i].cx;m->obs[i].cy=obs[i].cy;
        m->obs[i].ax=m->obs[i].ay=obs[i].radius;m->obs[i].angulo=0.0f;
        m->obs[i].vx=obs[i].vx;m->obs[i].vy=obs[i].vy;m->obs[i].tipo=0;}
}
void mundo_obstaculos_rect(Mundo* m,const FluidoObstaculoRect* obs,int n){
    if(!m||!obs){if(m)m->nobs=0;return;}
    if(n>64)n=64;
    if(n<0)n=0;
    m->nobs=n;
    for(int i=0;i<n;i++){m->obs[i].cx=obs[i].cx;m->obs[i].cy=obs[i].cy;
        m->obs[i].ax=obs[i].ax;m->obs[i].ay=obs[i].ay;
        m->obs[i].angulo=obs[i].angulo;
        m->obs[i].vx=obs[i].vx;m->obs[i].vy=obs[i].vy;m->obs[i].tipo=1;}
}
static int indice(Mundo* m,float x,float y){
    int i=(int)floorf(x/m->tam), j=(int)floorf(y/m->tam);
    if(i<0||j<0||i>=m->nx||j>=m->ny) return -1;
    return i*m->ny+j;
}
static void a_local(Mundo* m,int idx,float x,float y,float* lx,float* ly){
    int i=idx/m->ny, j=idx%m->ny;
    *lx=((x-i*m->tam)/m->tam)*2.0f-1.0f;
    *ly=((y-j*m->tam)/m->tam)*2.0f-1.0f;
}
void mundo_emitir(Mundo* m,float x,float y,float radio,float cantidad){
    if(!m)return;
    int idx=indice(m,x,y); if(idx<0||!m->parches[idx])return;
    float lx,ly; a_local(m,idx,x,y,&lx,&ly);
    fluido_emitir(m->parches[idx],lx,ly,radio/m->tam*2.0f,cantidad);
}
void mundo_emitir_por_segundo(Mundo* m,float x,float y,float radio,
                              float cantidad_por_segundo,float dt){
    if(dt>0.0f) mundo_emitir(m,x,y,radio,cantidad_por_segundo*dt);
}
void mundo_presupuesto(Mundo* m,int max_parches){
    if(m)m->presupuesto=max_parches;}
void mundo_paso(Mundo* m,float dt,float jx,float jy,float radio_activo){
    if(!m)return;
    m->activos=0; m->fotograma++;
    /* Ordenar parches candidatos por distancia para aplicar presupuesto */
    int* cand=m->cand; float* dist=m->dist; int nc=0;
    memset(m->simulado,0,m->nx*m->ny);
    for(int i=0;i<m->nx;i++)for(int j=0;j<m->ny;j++){
        float cx=(i+0.5f)*m->tam, cy=(j+0.5f)*m->tam;
        float d=sqrtf((cx-jx)*(cx-jx)+(cy-jy)*(cy-jy));
        if(d<=radio_activo){cand[nc]=i*m->ny+j;dist[nc]=d;nc++;}
    }
    /* qsort O(N log N); buffers en el heap, cero pila por fotograma */
    ParDist* pares=(ParDist*)m->pares;
    for(int a=0;a<nc;a++){pares[a].d=dist[a];pares[a].idx=cand[a];}
    qsort(pares,nc,sizeof(ParDist),cmp_par);
    for(int a=0;a<nc;a++)cand[a]=pares[a].idx;
    int* orden=m->orden; for(int a=0;a<nc;a++)orden[cand[a]]=a;
    m->en_radio=nc;
    for(int i=0;i<m->nx;i++)for(int j=0;j<m->ny;j++){
        int idx=i*m->ny+j;
        float cx=(i+0.5f)*m->tam, cy=(j+0.5f)*m->tam;
        float d=sqrtf((cx-jx)*(cx-jx)+(cy-jy)*(cy-jy));
        if(d>radio_activo) continue;
        /* Presupuesto: fuera del cupo, alternar fotogramas con dt doble */
        int ord=orden[idx];
        if(m->presupuesto>0&&ord>=m->presupuesto&&((m->fotograma+ord)%2!=0)) continue;
        float dtp=(m->presupuesto>0&&ord>=m->presupuesto)?dt*2.0f:dt;
        if(!m->parches[idx]){
            int rej=(d<1.0f*m->tam)?48:24; /* LOD por distancia */
            m->parches[idx]=fluido_crear(m->pesos,rej);
            if(!m->parches[idx])continue;
            m->rejilla[idx]=rej;
        }
        FluidoObstaculoEx locales[64]; int nl=0;
        for(int o=0;o<m->nobs;o++){
            float dx=m->obs[o].cx-cx, dy=m->obs[o].cy-cy;
            float radio=sqrtf(m->obs[o].ax*m->obs[o].ax+
                              m->obs[o].ay*m->obs[o].ay);
            if(sqrtf(dx*dx+dy*dy)<m->tam+radio){
                float lx,ly; a_local(m,idx,m->obs[o].cx,m->obs[o].cy,&lx,&ly);
                locales[nl]=m->obs[o];
                locales[nl].cx=lx; locales[nl].cy=ly;
                locales[nl].ax=m->obs[o].ax/m->tam*2.0f;
                locales[nl].ay=m->obs[o].ay/m->tam*2.0f;
                nl++;
            }
        }
        fluido_obstaculos_ex(m->parches[idx],locales,nl);
        fluido_paso(m->parches[idx],dtp);
        m->simulado[idx]=1; m->activos++;
    }
    /* Intercambio de halo: el humo cruza la frontera entre parches */
    for(int i=0;i<m->nx;i++)for(int j=0;j<m->ny;j++){
        int idx=i*m->ny+j; if(!m->parches[idx]||!m->simulado[idx])continue;
        float x0=i*m->tam, y0=j*m->tam;
        for(int s2=0;s2<24;s2++){
            float t=(s2+0.5f)/24.0f;
            float pts[4][2]={{x0-0.03f,y0+t*m->tam},{x0+m->tam+0.03f,y0+t*m->tam},
                             {x0+t*m->tam,y0-0.03f},{x0+t*m->tam,y0+m->tam+0.03f}};
            for(int q=0;q<4;q++){
                float h=mundo_humo(m,pts[q][0],pts[q][1]);
                if(h>0.001f){
                    float lx,ly; a_local(m,idx,pts[q][0],pts[q][1],&lx,&ly);
                    if(lx<-1)lx=-1;
                    if(lx>1)lx=1;
                    if(ly<-1)ly=-1;
                    if(ly>1)ly=1;
                    fluido_fijar_humo(m->parches[idx],lx,ly,h);
                }
            }
        }
    }
}
int mundo_parches_activos(Mundo* m){return m?m->activos:0;}
int mundo_parches_en_radio(Mundo* m){return m?m->en_radio:0;}
float mundo_humo(Mundo* m,float x,float y){
    if(!m)return 0.0f;
    int idx=indice(m,x,y); if(idx<0||!m->parches[idx])return 0.0f;
    float lx,ly; a_local(m,idx,x,y,&lx,&ly);
    return fluido_humo(m->parches[idx],lx,ly);
}
void mundo_velocidad(Mundo* m,float x,float y,float* vx,float* vy){
    if(!m){*vx=1.0f;*vy=0.0f;return;}
    int idx=indice(m,x,y);
    if(idx<0||!m->parches[idx]){*vx=1.0f;*vy=0.0f;return;}
    float lx,ly; a_local(m,idx,x,y,&lx,&ly);
    fluido_velocidad(m->parches[idx],lx,ly,vx,vy);
}
void mundo_render_rgba(Mundo* m,unsigned char* rgba,int ancho,int alto){
    if(!m||!rgba||ancho<2||alto<2)return;
    float W=m->nx*m->tam, H=m->ny*m->tam;
    for(int j=0;j<alto;j++)for(int i=0;i<ancho;i++){
        float x=(float)i/(ancho-1)*W, y=(1.0f-(float)j/(alto-1))*H;
        float c=mundo_humo(m,x,y); if(c<0)c=0; if(c>1)c=1;
        unsigned char* p=&rgba[(j*ancho+i)*4];
        p[0]=(unsigned char)(255*c);p[1]=(unsigned char)(200*c);
        p[2]=(unsigned char)(255*(0.25f+0.75f*c));p[3]=255;
    }
}
