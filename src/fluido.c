#include "../include/fluido.h"
#include "hexa_brain.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

struct Fluido {
    HexaBrainModel* modelo;
    int G;
    float t, re;
    float factor_emision; /* calibracion de masa por rejilla (0.12) */
    FluidoObstaculoEx obs[64]; int nobs;
    float *xs,*ys,*sdf,*nx,*ny,*vx,*vy,*pr,*humo,*humo2;
    float *rx,*ry,*rnx,*rny,*rsdf,*rvx,*rvy,*rpr; int *cercano;
    float *rtipo,*rax,*ray,*rang,*rlx,*rly;
    float *avx,*avy,*apr,*aw,*rw; /* acumuladores mezcla multi-obstaculo */
    int *lista; /* puntos evaluados por obstaculo */
};
static float sigma_pade(float a){ /* Pade tanh del README TITAN */
    if(a>3.0f)return 1.0f;
    if(a<-3.0f)return -1.0f;
    float a2=a*a; return a*(27.0f+a2)/(27.0f+9.0f*a2);
}
/* SDF exacta y normal exterior del obstaculo (circulo o rectangulo
   girado). Dentro del rectangulo la normal es la del lado mas cercano
   (eje de menor penetracion), para la proyeccion dura. */
static float sdf_obstaculo_cs(const FluidoObstaculoEx* o,float x,float y,
                           float* nx,float* ny,float c,float sn){
    float dx=x-o->cx, dy=y-o->cy;
    if(o->tipo==0){
        float d=sqrtf(dx*dx+dy*dy+1e-12f);
        *nx=dx/d; *ny=dy/d;
        return d-o->ax;
    }
    float lx=c*dx+sn*dy, ly=-sn*dx+c*dy;
    float qx=fabsf(lx)-o->ax, qy=fabsf(ly)-o->ay;
    float ox=qx>0?qx:0.0f, oy=qy>0?qy:0.0f;
    float fuera=sqrtf(ox*ox+oy*oy);
    float dentro=(qx>qy?qx:qy)<0.0f?(qx>qy?qx:qy):0.0f;
    float nlx,nly;
    if(qx>0.0f||qy>0.0f){
        float clx=lx<-o->ax?-o->ax:(lx>o->ax?o->ax:lx);
        float cly=ly<-o->ay?-o->ay:(ly>o->ay?o->ay:ly);
        float vx=lx-clx, vy=ly-cly;
        float d=sqrtf(vx*vx+vy*vy+1e-12f);
        nlx=vx/d; nly=vy/d;
    }else if(qx>qy){ nlx=lx>=0?1.0f:-1.0f; nly=0.0f; }
    else { nlx=0.0f; nly=ly>=0?1.0f:-1.0f; }
    *nx=c*nlx-sn*nly; *ny=sn*nlx+c*nly;
    return fuera+dentro;
}
static float sdf_obstaculo(const FluidoObstaculoEx* o,float x,float y,
                           float* nx,float* ny){
    return sdf_obstaculo_cs(o,x,y,nx,ny,cosf(o->angulo),sinf(o->angulo));
}
Fluido* fluido_crear(const char* pesos, int rejilla){
    if(!pesos||rejilla<8||rejilla>1024)return NULL;
    Fluido* f=calloc(1,sizeof(Fluido));
    if(!f)return NULL;
    f->G=rejilla; f->re=100.0f;
    /* Calibracion empirica de emision por rejilla (0.12): el stencil
       sigma no conserva masa y la masa integral a 5 s variaba
       1,79/1,68/1,65/1,39 entre rejillas 32/48/64/128 (bench
       invarianza_dt). Factor (G/64)^0.25 sobre 64 y ^0.12 bajo 64
       deja la masa en 1,50/1,55/1,65/1,66 aprox. en esa escena;
       calibracion de una escena, no conservacion exacta. La
       difusion lineal sin sigma explota (sigma estabiliza). */
    f->factor_emision=powf(rejilla/64.0f, rejilla>=64?0.25f:0.12f);
    f->modelo=hexa_brain_create();
    if(!f->modelo){free(f);return NULL;}
    if(hexa_brain_load(f->modelo,pesos)!=0){
        hexa_brain_destroy(f->modelo);free(f);return NULL;}
    int N=rejilla*rejilla;
    f->xs=malloc(N*4);f->ys=malloc(N*4);f->sdf=malloc(N*4);f->nx=malloc(N*4);
    f->ny=malloc(N*4);f->vx=malloc(N*4);f->vy=malloc(N*4);f->pr=malloc(N*4);
    f->humo=calloc(N,4);f->humo2=calloc(N,4);
    f->rx=malloc(N*4);f->ry=malloc(N*4);f->rnx=malloc(N*4);f->rny=malloc(N*4);
    f->rsdf=malloc(N*4);f->rvx=malloc(N*4);f->rvy=malloc(N*4);f->rpr=malloc(N*4);
    f->cercano=malloc(N*sizeof(int));
    f->rtipo=malloc(N*4);f->rax=malloc(N*4);f->ray=malloc(N*4);f->rang=malloc(N*4);
    f->rlx=malloc(N*4);f->rly=malloc(N*4);
    f->avx=malloc(N*4);f->avy=malloc(N*4);f->apr=malloc(N*4);
    f->aw=malloc(N*4);f->rw=malloc(N*4);f->lista=malloc(N*sizeof(int));
    if(!f->xs||!f->ys||!f->sdf||!f->nx||!f->ny||!f->vx||!f->vy||!f->pr
       ||!f->humo||!f->humo2||!f->rx||!f->ry||!f->rnx||!f->rny||!f->rsdf
       ||!f->rvx||!f->rvy||!f->rpr||!f->cercano||!f->rtipo||!f->rax
       ||!f->ray||!f->rang||!f->rlx||!f->rly||!f->avx||!f->avy||!f->apr
       ||!f->aw||!f->rw||!f->lista){fluido_destruir(f);return NULL;}
    for(int i=0;i<rejilla;i++)for(int j=0;j<rejilla;j++){
        f->xs[i*rejilla+j]=-1.0f+2.0f*i/(rejilla-1);
        f->ys[i*rejilla+j]=-1.0f+2.0f*j/(rejilla-1);
    }
    return f;
}
void fluido_destruir(Fluido* f){
    if(!f)return;
    hexa_brain_destroy(f->modelo);
    free(f->xs);free(f->ys);free(f->sdf);free(f->nx);free(f->ny);
    free(f->vx);free(f->vy);free(f->pr);free(f->humo);free(f->humo2);free(f->rx);free(f->ry);free(f->rnx);free(f->rny);
    free(f->rsdf);free(f->rvx);free(f->rvy);free(f->rpr);free(f->cercano);
    free(f->rtipo);free(f->rax);free(f->ray);free(f->rang);
    free(f->rlx);free(f->rly);
    free(f->avx);free(f->avy);free(f->apr);free(f->aw);free(f->rw);free(f->lista);free(f);
}
void fluido_obstaculos_ex(Fluido* f,const FluidoObstaculoEx* obs,int n){
    if(!f||!obs){if(f)f->nobs=0;return;}
    if(n>64)n=64;
    if(n<0)n=0;
    f->nobs=n; memcpy(f->obs,obs,n*sizeof(FluidoObstaculoEx));
}
void fluido_obstaculos(Fluido* f,const FluidoObstaculo* obs,int n){
    if(!f||!obs){if(f)f->nobs=0;return;}
    if(n>64)n=64;
    if(n<0)n=0;
    f->nobs=n;
    for(int i=0;i<n;i++){f->obs[i].cx=obs[i].cx;f->obs[i].cy=obs[i].cy;
        f->obs[i].ax=f->obs[i].ay=obs[i].radius;f->obs[i].angulo=0.0f;
        f->obs[i].vx=0.0f;f->obs[i].vy=0.0f;f->obs[i].tipo=0;}
}
void fluido_obstaculos_vel(Fluido* f,const FluidoObstaculoVel* obs,int n){
    if(!f||!obs){if(f)f->nobs=0;return;}
    if(n>64)n=64;
    if(n<0)n=0;
    f->nobs=n;
    for(int i=0;i<n;i++){f->obs[i].cx=obs[i].cx;f->obs[i].cy=obs[i].cy;
        f->obs[i].ax=f->obs[i].ay=obs[i].radius;f->obs[i].angulo=0.0f;
        f->obs[i].vx=obs[i].vx;f->obs[i].vy=obs[i].vy;f->obs[i].tipo=0;}
}
void fluido_obstaculos_rect(Fluido* f,const FluidoObstaculoRect* obs,int n){
    if(!f||!obs){if(f)f->nobs=0;return;}
    if(n>64)n=64;
    if(n<0)n=0;
    f->nobs=n;
    for(int i=0;i<n;i++){f->obs[i].cx=obs[i].cx;f->obs[i].cy=obs[i].cy;
        f->obs[i].ax=obs[i].ax;f->obs[i].ay=obs[i].ay;
        f->obs[i].angulo=obs[i].angulo;
        f->obs[i].vx=obs[i].vx;f->obs[i].vy=obs[i].vy;f->obs[i].tipo=1;}
}
void fluido_reynolds(Fluido* f,float re){if(f)f->re=re;}
void fluido_emitir(Fluido* f,float x,float y,float radio,float cantidad){
    if(!f||radio<=0.0f)return;
    int G=f->G;
    for(int i=0;i<G;i++)for(int j=0;j<G;j++){
        float dx=f->xs[i*G+j]-x, dy=f->ys[i*G+j]-y;
        float d2=dx*dx+dy*dy;
        if(d2<radio*radio) f->humo[i*G+j]+=cantidad*f->factor_emision*expf(-d2/(radio*radio*0.5f));
    }
}
void fluido_emitir_por_segundo(Fluido* f,float x,float y,float radio,
                               float cantidad_por_segundo,float dt){
    if(dt>0.0f) fluido_emitir(f,x,y,radio,cantidad_por_segundo*dt);
}
static float muestra(Fluido* f,const float* campo,float x,float y){
    int G=f->G;
    float fx=(x+1.0f)*0.5f*(G-1), fy=(y+1.0f)*0.5f*(G-1);
    if(fx<0)fx=0;
    if(fx>G-1.001f)fx=G-1.001f;
    if(fy<0)fy=0;
    if(fy>G-1.001f)fy=G-1.001f;
    int i=(int)fx,j=(int)fy; float ax=fx-i,ay=fy-j;
    return (campo[i*G+j]*(1-ax)+campo[(i+1)*G+j]*ax)*(1-ay)
         + (campo[i*G+j+1]*(1-ax)+campo[(i+1)*G+j+1]*ax)*ay;
}
void fluido_paso(Fluido* f,float dt){
    if(!f)return;
    int G=f->G, N=G*G;
    float oc[64],osn[64];
    for(int o=0;o<f->nobs;o++){oc[o]=cosf(f->obs[o].angulo);osn[o]=sinf(f->obs[o].angulo);}
    for(int k=0;k<N;k++){
        float best=1e30f, segundo=1e30f;
        f->sdf[k]=1.0f; f->nx[k]=1.0f; f->ny[k]=0.0f; f->cercano[k]=-1;
        for(int o=0;o<f->nobs;o++){
            float onx,ony;
            float sd=sdf_obstaculo_cs(&f->obs[o],f->xs[k],f->ys[k],&onx,&ony,oc[o],osn[o]);
            if(sd<best){segundo=best;best=sd;f->sdf[k]=sd;f->nx[k]=onx;f->ny[k]=ony;f->cercano[k]=o;}
            else if(sd<segundo)segundo=sd;
        }
        /* mezcla solo donde el segundo obstaculo pesa: fuera del
           solido y sdf2-sdf1<0,35 (peso relativo >~10% con tau=0,15);
           el resto usa solo el mas cercano, como antes de 0.12 */
        if(f->nobs>=2 && best>=0.0f && segundo-best<0.35f)
            f->cercano[k]|=1024;
    }
    /* Velocidad del obstaculo por transformacion de Galileo + rotacion:
       en el marco del obstaculo el flujo relativo es (1-vx,-vy); se rota
       ese marco al eje x que conoce la red, se escala por su modulo y se
       vuelve al marco del laboratorio sumando la velocidad del obstaculo. */
    if(f->nobs==0){
        hexa_brain_infer_batch_ex(f->modelo,f->xs,f->ys,f->sdf,f->nx,f->ny,
                                  NULL,NULL,NULL,NULL,NULL,NULL,
                                  f->t,f->re,HEXA_MODE_ECO,f->vx,f->vy,f->pr,N);
    } else {
        /* 0.12: con >=2 obstaculos, mezcla ponderada por SDF de los
           campos de cada obstaculo (pesos exp(-sdf/0.15), dentro del
           solido manda el mas cercano). Medido contra solver en
           escenas de 2 obstaculos: RMSE u medio 0,245 -> 0,221
           (tau=0.2 fuera de linea; 0.15 compromiso). Con 1 obstaculo
           el camino es el historico, identico. Coste acotado: solo
           se mezcla donde sdf2-sdf1<0,35; el resto, un obstaculo. */
        int mezclar=f->nobs>=2;
        if(mezclar){
            memset(f->avx,0,N*4);memset(f->avy,0,N*4);
            memset(f->apr,0,N*4);memset(f->aw,0,N*4);
        }
        for(int o=0;o<f->nobs;o++){
            float urx=1.0f-f->obs[o].vx, ury=-f->obs[o].vy;
            float esc=sqrtf(urx*urx+ury*ury+1e-12f);
            float co=urx/esc, si=ury/esc;
            /* Angulo del obstaculo en el marco girado al flujo. Para el
               rectangulo se normaliza por su simetria (angulo+pi es el
               mismo; angulo+-pi/2 intercambia ax/ay) a [-pi/4,pi/4],
               dentro del rango entrenado. */
            float ang_ef=f->obs[o].angulo-atan2f(ury,urx);
            float ax_ef=f->obs[o].ax, ay_ef=f->obs[o].ay;
            if(f->obs[o].tipo==1){
                const float PI=3.14159265f;
                while(ang_ef>PI/2)ang_ef-=PI;
                while(ang_ef<-PI/2)ang_ef+=PI;
                if(ang_ef>PI/4){ang_ef-=PI/2;float tmp=ax_ef;ax_ef=ay_ef;ay_ef=tmp;}
                if(ang_ef<-PI/4){ang_ef+=PI/2;float tmp=ax_ef;ax_ef=ay_ef;ay_ef=tmp;}
            }else ang_ef=0.0f;
            float ca=cosf(ang_ef), sa=sinf(ang_ef);
            int m=0;
            for(int k=0;k<N;k++){
                int cercano_o=(f->cercano[k]&1023)==o;
                int mezcla_k=(f->cercano[k]&1024)!=0;
                if(!cercano_o && !mezcla_k)continue;
                float dx=f->xs[k]-f->obs[o].cx, dy=f->ys[k]-f->obs[o].cy;
                float snx=f->nx[k], sny=f->ny[k], ssdf=f->sdf[k];
                if(mezcla_k){
                    ssdf=sdf_obstaculo_cs(&f->obs[o],f->xs[k],f->ys[k],
                                          &snx,&sny,oc[o],osn[o]);
                    if(!cercano_o && ssdf-f->sdf[k]>=0.35f)continue;
                    float sc=ssdf<-0.5f?-0.5f:(ssdf>2.0f?2.0f:ssdf);
                    f->rw[m]=expf(-sc/0.15f);
                }
                f->lista[m]=k;
                f->rx[m]=f->obs[o].cx+co*dx+si*dy;
                f->ry[m]=f->obs[o].cy-si*dx+co*dy;
                f->rnx[m]=co*snx+si*sny;
                f->rny[m]=-si*snx+co*sny;
                f->rsdf[m]=ssdf;
                f->rtipo[m]=(float)f->obs[o].tipo;
                f->rax[m]=ax_ef; f->ray[m]=ay_ef; f->rang[m]=ang_ef;
                /* locales v3: punto en el marco girado al flujo,
                   relativo al centro y girado -ang_ef (marco del
                   obstaculo; si hubo intercambio ax/ay por simetria,
                   ang_ef ya es el efectivo) */
                float dxr=f->rx[m]-f->obs[o].cx, dyr=f->ry[m]-f->obs[o].cy;
                f->rlx[m]=ca*dxr+sa*dyr;
                f->rly[m]=-sa*dxr+ca*dyr;
                m++;
            }
            float re_o=f->re*esc; if(re_o<20.0f)re_o=20.0f; if(re_o>500.0f)re_o=500.0f;
            hexa_brain_infer_batch_ex(f->modelo,f->rx,f->ry,f->rsdf,f->rnx,f->rny,
                                      f->rtipo,f->rax,f->ray,f->rang,
                                      f->rlx,f->rly,
                                      f->t,re_o,HEXA_MODE_ECO,f->rvx,f->rvy,f->rpr,m);
            for(int idx=0;idx<m;idx++){
                int k=f->lista[idx];
                float ux=esc*f->rvx[idx], uy=esc*f->rvy[idx];
                float lvx=co*ux-si*uy+f->obs[o].vx;
                float lvy=si*ux+co*uy+f->obs[o].vy;
                if(f->cercano[k]&1024){
                    float w=f->rw[idx];
                    f->avx[k]+=w*lvx; f->avy[k]+=w*lvy;
                    f->apr[k]+=w*f->rpr[idx]; f->aw[k]+=w;
                }else{
                    f->vx[k]=lvx; f->vy[k]=lvy; f->pr[k]=f->rpr[idx];
                }
            }
        }
        if(mezclar)for(int k=0;k<N;k++) if(f->cercano[k]&1024){
            float iw=f->aw[k]>0.0f?1.0f/f->aw[k]:0.0f;
            f->vx[k]=f->avx[k]*iw; f->vy[k]=f->avy[k]*iw;
            f->pr[k]=f->apr[k]*iw;
        }
    }
    /* Transporte con difusion dimensionalmente coherente (0.9.1).
       Referencia historica: dt0=1/60, rejilla 64 (h0=2/63), donde el
       paso era 0,75*adv+0,25*c+0,08*sigma(2*lap). En regimen lineal
       sigma(z)~z, asi que el termino equivale a difusion explicita
       D*dt*laplaciano con numero de difusion alpha=D*dt/h^2=0,16.
       Se fija ese D fisico (D=0,16*h0^2/dt0 ~= 0,00968 dom^2/s) y
       alpha escala con dt/h^2: coef=alpha/2 reproduce el 0,08 en la
       referencia y da la misma difusividad a cualquier dt/rejilla.
       La mezcla reservoir 0,75/0,25 se mantiene por subpaso: da una
       velocidad efectiva 0,75*u independiente de dt en primer orden.
       Estabilidad: la difusion explicita exige alpha<=0,25; se
       subdivide el paso para alpha_sub<=0,20 (tambien acota el CFL
       de adveccion), reutilizando el campo de velocidad ya calculado.
       Con dt<=0 no hay transporte. */
    if(dt>0.0f){
        float h=2.0f/(G-1), h0=2.0f/63.0f;
        float alpha=0.16f*(dt*60.0f)*(h0/h)*(h0/h);
        int nsub=(int)ceilf(alpha/0.20f);
        if(nsub<1)nsub=1;
        if(nsub>64)nsub=64;
        float dts=dt/nsub;
        float coef_dif=0.5f*alpha/nsub;
        for(int sub=0;sub<nsub;sub++){
#pragma omp parallel for schedule(static)
            for(int i=1;i<G-1;i++)for(int j=1;j<G-1;j++){
                int k=i*G+j;
                float adv=muestra(f,f->humo,f->xs[k]-dts*f->vx[k],f->ys[k]-dts*f->vy[k]);
                float lap=f->humo[k-G]+f->humo[k+G]+f->humo[k-1]+f->humo[k+1]-4.0f*f->humo[k];
                f->humo2[k]=0.65f*adv+0.25f*f->humo[k]+0.10f*adv+coef_dif*sigma_pade(2.0f*lap);
                if(f->sdf[k]<0)f->humo2[k]=0.0f;
            }
            for(int i=0;i<G;i++){
                f->humo2[i]=0.0f; f->humo2[(G-1)*G+i]=0.0f;
                f->humo2[i*G]=0.0f; f->humo2[i*G+G-1]=0.0f;
            }
            float* tmp=f->humo; f->humo=f->humo2; f->humo2=tmp;
        }
    }
    f->t+=dt;
}
void fluido_velocidad(Fluido* f,float x,float y,float* vx,float* vy){
    if(!f){*vx=1.0f;*vy=0.0f;return;}
    *vx=muestra(f,f->vx,x,y); *vy=muestra(f,f->vy,x,y);
}
float fluido_humo(Fluido* f,float x,float y){
    return f?muestra(f,f->humo,x,y):0.0f;}
void fluido_fijar_humo(Fluido* f,float x,float y,float valor){
    int G=f->G;
    int i=(int)((x+1.0f)*0.5f*(G-1)+0.5f), j=(int)((y+1.0f)*0.5f*(G-1)+0.5f);
    if(i<0)i=0;
    if(i>G-1)i=G-1;
    if(j<0)j=0;
    if(j>G-1)j=G-1;
    if(valor>f->humo[i*G+j]) f->humo[i*G+j]=valor;
}
void fluido_particulas(Fluido* f,float* px,float* py,int n,float dt){
    if(!f||!px||!py||n<=0)return;
    float oc[64],osn[64];
    for(int o=0;o<f->nobs;o++){oc[o]=cosf(f->obs[o].angulo);osn[o]=sinf(f->obs[o].angulo);}
#pragma omp parallel for schedule(static)
    for(int i=0;i<n;i++){
        float vx,vy; fluido_velocidad(f,px[i],py[i],&vx,&vy);
        px[i]+=vx*dt; py[i]+=vy*dt;
        for(int it=0;it<4;it++)for(int o=0;o<f->nobs;o++){
            float onx,ony;
            float sd=sdf_obstaculo_cs(&f->obs[o],px[i],py[i],&onx,&ony,oc[o],osn[o]);
            if(sd<0.01f){px[i]+=(0.01f-sd)*onx; py[i]+=(0.01f-sd)*ony;}
        }
        if(px[i]>1.0f){px[i]=-1.0f; py[i]=-0.9f+1.8f*((i*2654435761u)%1000)/1000.0f;}
    }
}
void fluido_render_rgba(Fluido* f,unsigned char* rgba,int ancho,int alto){
    if(!f||!rgba||ancho<2||alto<2)return;
    for(int j=0;j<alto;j++)for(int i=0;i<ancho;i++){
        float x=-1.0f+2.0f*i/(ancho-1), y=1.0f-2.0f*j/(alto-1);
        float c=fluido_humo(f,x,y); if(c<0)c=0; if(c>1)c=1;
        unsigned char* p=&rgba[(j*ancho+i)*4];
        int dentro=0;
        for(int o=0;o<f->nobs;o++){
            float onx,ony;
            if(sdf_obstaculo(&f->obs[o],x,y,&onx,&ony)<0.0f)dentro=1;
        }
        if(dentro){p[0]=p[1]=p[2]=50;}
        else{p[0]=(unsigned char)(255*c);p[1]=(unsigned char)(170*c);p[2]=(unsigned char)(255*(1-c));}
        p[3]=255;
    }
}

void fluido_render_sombreado(Fluido* f, unsigned char* rgba, int ancho, int alto){
    if(!f||!rgba||ancho<2||alto<2)return;
    int G=f->G;
    for(int j=0;j<alto;j++)for(int i=0;i<ancho;i++){
        float gx=(float)i/(ancho-1)*(G-1), gy=(float)(alto-1-j)/(alto-1)*(G-1);
        int ix=(int)gx, iy=(int)gy; if(ix>G-2)ix=G-2; if(iy>G-2)iy=G-2;
        float d=f->humo[ix*G+iy];
        float ddx=f->humo[(ix+1)*G+iy]-f->humo[(ix>0?ix-1:0)*G+iy];
        float ddy=f->humo[ix*G+(iy+1)]-f->humo[ix*G+(iy>0?iy-1:0)];
        float luz=0.55f+2.2f*(-ddx*0.7f-ddy*0.7f);
        if(luz<0.15f)luz=0.15f;
        if(luz>1.6f)luz=1.6f;
        float r=d*1.4f, g=d*1.15f, b=0.25f*d+ d*0.9f;
        unsigned char* px=rgba+(j*ancho+i)*4;
        px[0]=(unsigned char)(255*(r*luz>1?1:r*luz));
        px[1]=(unsigned char)(255*(g*luz>1?1:g*luz));
        px[2]=(unsigned char)(255*(b*luz>1?1:b*luz));
        px[3]=(unsigned char)(255*(d>1?1:d));
    }
}
