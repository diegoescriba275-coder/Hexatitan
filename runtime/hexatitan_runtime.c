/* Runtime unificado int8 multiagente. Autor: Didac (2026-12-21).
   Campo: replica la construccion de entradas v3 del motor
   (src/fluido.c fluido_paso: Galileo+rotacion, angulo efectivo
   normalizado por simetria, locales lx/ly, mezcla SDF tau=0.15
   donde sdf2-sdf1<0.35) pero evaluando la red QAT int8 de
   chip/hexa_int8.c y cacheando la rejilla. MPPI: replica
   agente_imagina/mppi_planner.c (K=64,H=8,dt=0.05,VMAX=0.9,
   drag=0.6,coste y warm start) + identidad/cautela de
   experimento_metacognitivo.py. */
#include "hexatitan_runtime.h"
#include "../chip/hexa_int8.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define DT 0.05
#define VMAX 0.9
#define DRAG 0.6
#define R_AG 0.03
#define MAXOBS 64

typedef struct {
    int activo;
    float px, py, fx, fy;
    double* plan;    /* [H][2] */
    double* seq;     /* [K][H][2] */
    double* coste;   /* [K] */
    uint64_t rng;
    double gauss_reserva;
    int gauss_tiene;
} Agente;

struct HexaRuntime {
    HexaInt8 red;
    RtConfig cfg;
    int G;
    float *cvx, *cvy;            /* campo cacheado [G*G] */
    float *inp, *sal;            /* buffers de evaluacion */
    float *avx, *avy, *aw;       /* acumuladores de mezcla */
    float *sdf1, *sdf2, *pesos; int *cercano;
    int *lista;
    RtObstaculo obs[MAXOBS];
    float oc[MAXOBS], osn[MAXOBS];
    int nobs, hay_escena;
    float re, t;
    Agente* agentes;
    int n_activos;
};

static int finito(float v){ return isfinite(v); }

RtConfig rt_config_defecto(int max_agentes){
    RtConfig c; memset(&c,0,sizeof c);
    c.rejilla=64; c.max_agentes=max_agentes;
    c.K=64; c.H=8; c.sigma_a=0.35f; c.temperatura=0.05f;
    c.identidad_radio=0.0f; c.coef_cautela=0.0f;
    return c;
}

HexaRuntime* rt_crear(const char* pesos, const RtConfig* cfg_in,
                      int* err){
    int e=RT_OK;
    if(!pesos || !cfg_in) e=RT_ERR_ARG;
    RtConfig cfg = cfg_in ? *cfg_in : rt_config_defecto(1);
    if(e==RT_OK && (cfg.rejilla<16||cfg.rejilla>256||
        cfg.max_agentes<1||cfg.max_agentes>4096||
        cfg.K<2||cfg.K>1024||cfg.H<2||cfg.H>64||
        !finito(cfg.sigma_a)||cfg.sigma_a<0||
        !finito(cfg.temperatura)||cfg.temperatura<=0||
        !finito(cfg.identidad_x)||!finito(cfg.identidad_y)||
        !finito(cfg.identidad_radio)||
        !finito(cfg.coef_cautela)||cfg.coef_cautela<0))
        e=RT_ERR_ARG;
    HexaRuntime* rt=NULL;
    if(e==RT_OK){
        rt=calloc(1,sizeof *rt);
        if(!rt) e=RT_ERR_MEMORIA;
    }
    if(e==RT_OK){
        rt->cfg=cfg; rt->G=cfg.rejilla;
        int N=rt->G*rt->G;
        rt->cvx=malloc(N*4); rt->cvy=malloc(N*4);
        rt->inp=malloc((size_t)N*13*4); rt->sal=malloc((size_t)N*3*4);
        rt->avx=malloc(N*4); rt->avy=malloc(N*4); rt->aw=malloc(N*4);
        rt->lista=malloc(N*sizeof(int));
        rt->sdf1=malloc(N*4); rt->sdf2=malloc(N*4);
        rt->pesos=malloc(N*4); rt->cercano=malloc(N*sizeof(int));
        rt->agentes=calloc(cfg.max_agentes,sizeof(Agente));
        if(!rt->cvx||!rt->cvy||!rt->inp||!rt->sal||!rt->avx||
           !rt->avy||!rt->aw||!rt->lista||!rt->agentes||
           !rt->sdf1||!rt->sdf2||!rt->pesos||!rt->cercano)
            e=RT_ERR_MEMORIA;
        for(int i=0;e==RT_OK&&i<cfg.max_agentes;i++){
            Agente* a=&rt->agentes[i];
            a->plan=malloc(sizeof(double)*cfg.H*2);
            a->seq=malloc(sizeof(double)*cfg.K*cfg.H*2);
            a->coste=malloc(sizeof(double)*cfg.K);
            if(!a->plan||!a->seq||!a->coste) e=RT_ERR_MEMORIA;
        }
    }
    if(e==RT_OK && hexa_int8_cargar(&rt->red,pesos)!=0)
        e=RT_ERR_PESOS;
    if(e!=RT_OK){ rt_destruir(rt); if(err)*err=e; return NULL; }
    if(err)*err=RT_OK;
    return rt;
}

void rt_destruir(HexaRuntime* rt){
    if(!rt) return;
    if(rt->agentes)
        for(int i=0;i<rt->cfg.max_agentes;i++){
            free(rt->agentes[i].plan); free(rt->agentes[i].seq);
            free(rt->agentes[i].coste);
        }
    free(rt->agentes);
    free(rt->cvx); free(rt->cvy); free(rt->inp); free(rt->sal);
    free(rt->avx); free(rt->avy); free(rt->aw); free(rt->lista);
    free(rt->sdf1); free(rt->sdf2); free(rt->pesos); free(rt->cercano);
    free(rt);
}

/* SDF exacta + normal, como sdf_obstaculo_cs del motor. */
static float sdf_cs(const RtObstaculo* o,float x,float y,
                    float* nx,float* ny,float c,float sn){
    float dx=x-o->cx, dy=y-o->cy;
    if(o->tipo==0){
        float d=sqrtf(dx*dx+dy*dy+1e-12f);
        *nx=dx/d; *ny=dy/d; return d-o->ax;
    }
    float lx=c*dx+sn*dy, ly=-sn*dx+c*dy;
    float qx=fabsf(lx)-o->ax, qy=fabsf(ly)-o->ay;
    float ox=qx>0?qx:0.0f, oy=qy>0?qy:0.0f;
    float fuera=sqrtf(ox*ox+oy*oy);
    float mn=qx>qy?qx:qy;
    float dentro=mn<0.0f?mn:0.0f;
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

int rt_fijar_escena(HexaRuntime* rt,const RtObstaculo* obs,int n,
                    float re,float t){
    if(!rt||n<0||n>MAXOBS||(n>0&&!obs)||!finito(re)||!finito(t))
        return RT_ERR_ARG;
    for(int i=0;i<n;i++){
        const RtObstaculo* o=&obs[i];
        if((o->tipo!=0&&o->tipo!=1)||!finito(o->cx)||!finito(o->cy)||
           !finito(o->ax)||!finito(o->ay)||o->ax<=0||o->ay<=0||
           !finito(o->angulo)||!finito(o->vx)||!finito(o->vy))
            return RT_ERR_ARG;
    }
    if(n>0) memcpy(rt->obs,obs,n*sizeof(RtObstaculo));
    rt->nobs=n; rt->re=re<20?20:(re>500?500:re); rt->t=t;
    for(int o=0;o<n;o++){
        rt->oc[o]=cosf(rt->obs[o].angulo);
        rt->osn[o]=sinf(rt->obs[o].angulo);
    }
    int G=rt->G, N=G*G;
    float st=sinf(2.0f*t);
    /* Por punto: obstaculo mas cercano y segundo (para mezcla). */
    /* Reutiliza avx/avy/aw como sdf1/sdf2/cercano temporal en la
       primera pasada solo si no hay mezcla; mas simple: arrays
       locales via inp/sal no. Se usan buffers dedicados abajo. */
    /* sdf1 en avx, sdf2 en avy, cercano en lista (antes de usarla
       como lista de evaluacion, se copia a aw como float). */
    for(int i=0;i<G;i++)for(int j=0;j<G;j++){
        int k=i*G+j;
        float x=-1.0f+2.0f*i/(G-1), y=-1.0f+2.0f*j/(G-1);
        float best=1e30f, segundo=1e30f; int cercano=-1;
        for(int o=0;o<n;o++){
            float onx,ony;
            float sd=sdf_cs(&rt->obs[o],x,y,&onx,&ony,
                            rt->oc[o],rt->osn[o]);
            if(sd<best){segundo=best;best=sd;cercano=o;}
            else if(sd<segundo)segundo=sd;
        }
        rt->avx[k]=best; rt->avy[k]=segundo;
        rt->aw[k]=(float)cercano;
        rt->cvx[k]=0; rt->cvy[k]=0;
    }
    if(n==0){
        float ren=(rt->re-250.0f)/250.0f;
        for(int i=0;i<G;i++)for(int j=0;j<G;j++){
            int k=i*G+j; float* e=rt->inp+(size_t)k*13;
            e[0]=-1.0f+2.0f*i/(G-1); e[1]=-1.0f+2.0f*j/(G-1);
            e[2]=st; e[3]=ren; e[4]=1.0f; e[5]=1.0f; e[6]=0.0f;
            e[7]=0; e[8]=0.2f; e[9]=0.2f; e[10]=0; e[11]=0; e[12]=0;
        }
        hexa_int8_eco(&rt->red,rt->inp,rt->sal,N);
        for(int k=0;k<N;k++){
            rt->cvx[k]=rt->sal[k*3]; rt->cvy[k]=rt->sal[k*3+1];
        }
        rt->hay_escena=1;
        return RT_OK;
    }
    float* sdf1=rt->sdf1; float* sdf2=rt->sdf2;
    int* cercano=rt->cercano; float* pesos=rt->pesos;
    memcpy(sdf1,rt->avx,N*4); memcpy(sdf2,rt->avy,N*4);
    for(int k=0;k<N;k++) cercano[k]=(int)rt->aw[k];
    memset(rt->avx,0,N*4); memset(rt->avy,0,N*4);
    memset(rt->aw,0,N*4);
    int mezclar=n>=2;
    for(int o=0;o<n;o++){
        const RtObstaculo* ob=&rt->obs[o];
        float urx=1.0f-ob->vx, ury=-ob->vy;
        float esc=sqrtf(urx*urx+ury*ury+1e-12f);
        float co=urx/esc, si=ury/esc;
        float ang_ef=ob->angulo-atan2f(ury,urx);
        float ax_ef=ob->ax, ay_ef=ob->ay;
        if(ob->tipo==1){
            const float PI=3.14159265f;
            while(ang_ef>PI/2)ang_ef-=PI;
            while(ang_ef<-PI/2)ang_ef+=PI;
            if(ang_ef>PI/4){ang_ef-=PI/2;float tmp=ax_ef;ax_ef=ay_ef;ay_ef=tmp;}
            if(ang_ef<-PI/4){ang_ef+=PI/2;float tmp=ax_ef;ax_ef=ay_ef;ay_ef=tmp;}
        }else ang_ef=0.0f;
        float ca=cosf(ang_ef), sa=sinf(ang_ef);
        float re_o=rt->re*esc;
        if(re_o<20)re_o=20;
        if(re_o>500)re_o=500;
        float ren=(re_o-250.0f)/250.0f;
        int m=0;
        for(int i=0;i<G;i++)for(int j=0;j<G;j++){
            int k=i*G+j;
            int es_cercano=cercano[k]==o;
            int mezcla_k=mezclar&&sdf1[k]>=0.0f&&sdf2[k]-sdf1[k]<0.35f;
            if(!es_cercano&&!mezcla_k)continue;
            float x=-1.0f+2.0f*i/(G-1), y=-1.0f+2.0f*j/(G-1);
            float snx,sny,ssdf;
            ssdf=sdf_cs(ob,x,y,&snx,&sny,rt->oc[o],rt->osn[o]);
            if(mezcla_k){
                if(!es_cercano&&ssdf-sdf1[k]>=0.35f)continue;
                float sc=ssdf<-0.5f?-0.5f:(ssdf>2.0f?2.0f:ssdf);
                pesos[m]=expf(-sc/0.15f);
            }
            float dx=x-ob->cx, dy=y-ob->cy;
            float rx=ob->cx+co*dx+si*dy;
            float ry=ob->cy-si*dx+co*dy;
            float dxr=rx-ob->cx, dyr=ry-ob->cy;
            float* e=rt->inp+(size_t)m*13;
            e[0]=rx; e[1]=ry; e[2]=st; e[3]=ren;
            e[4]=ssdf<-1?-1:(ssdf>1?1:ssdf);
            e[5]=co*snx+si*sny; e[6]=-si*snx+co*sny;
            e[7]=(float)ob->tipo; e[8]=ax_ef; e[9]=ay_ef;
            e[10]=ang_ef;
            e[11]=0.5f*(ca*dxr+sa*dyr);
            e[12]=0.5f*(-sa*dxr+ca*dyr);
            rt->lista[m]=k;
            m++;
        }
        hexa_int8_eco(&rt->red,rt->inp,rt->sal,m);
        for(int idx=0;idx<m;idx++){
            int k=rt->lista[idx];
            float ux=esc*rt->sal[idx*3], uy=esc*rt->sal[idx*3+1];
            float lvx=co*ux-si*uy+ob->vx;
            float lvy=si*ux+co*uy+ob->vy;
            int mezcla_k=mezclar&&sdf1[k]>=0.0f&&sdf2[k]-sdf1[k]<0.35f;
            if(mezcla_k){
                float w=pesos[idx];
                rt->avx[k]+=w*lvx; rt->avy[k]+=w*lvy; rt->aw[k]+=w;
            }else{
                rt->cvx[k]=lvx; rt->cvy[k]=lvy;
            }
        }
    }
    if(mezclar)for(int k=0;k<N;k++)
        if(sdf1[k]>=0.0f&&sdf2[k]-sdf1[k]<0.35f){
            float iw=rt->aw[k]>0?1.0f/rt->aw[k]:0.0f;
            rt->cvx[k]=rt->avx[k]*iw; rt->cvy[k]=rt->avy[k]*iw;
        }
    rt->hay_escena=1;
    return RT_OK;
}

static float muestra(const HexaRuntime* rt,const float* campo,
                     float x,float y){
    int G=rt->G;
    float fx=(x+1.0f)*0.5f*(G-1), fy=(y+1.0f)*0.5f*(G-1);
    if(fx<0)fx=0;
    if(fx>G-1.001f)fx=G-1.001f;
    if(fy<0)fy=0;
    if(fy>G-1.001f)fy=G-1.001f;
    int i=(int)fx,j=(int)fy; float ax=fx-i,ay=fy-j;
    return (campo[i*G+j]*(1-ax)+campo[(i+1)*G+j]*ax)*(1-ay)
         + (campo[i*G+j+1]*(1-ax)+campo[(i+1)*G+j+1]*ax)*ay;
}

int rt_campo(const HexaRuntime* rt,float x,float y,
             float* vx,float* vy){
    if(!rt||!vx||!vy||!finito(x)||!finito(y))return RT_ERR_ARG;
    if(!rt->hay_escena)return RT_ERR_ESCENA;
    *vx=muestra(rt,rt->cvx,x,y); *vy=muestra(rt,rt->cvy,x,y);
    return RT_OK;
}

float rt_sdf(const HexaRuntime* rt,float x,float y){
    if(!rt||!rt->hay_escena)return 9.0f;
    float d=9.0f;
    for(int o=0;o<rt->nobs;o++){
        float nx,ny;
        float sd=sdf_cs(&rt->obs[o],x,y,&nx,&ny,rt->oc[o],rt->osn[o]);
        if(sd<d)d=sd;
    }
    return d;
}

int rt_agente_fijar(HexaRuntime* rt,int i,float px,float py,
                    float fx,float fy,unsigned long long semilla){
    if(!rt)return RT_ERR_ARG;
    if(i<0||i>=rt->cfg.max_agentes)return RT_ERR_AGENTE;
    if(!finito(px)||!finito(py)||!finito(fx)||!finito(fy))
        return RT_ERR_ARG;
    Agente* a=&rt->agentes[i];
    if(!a->activo){a->activo=1;rt->n_activos++;}
    a->px=px;a->py=py;a->fx=fx;a->fy=fy;
    for(int h=0;h<rt->cfg.H;h++){
        a->plan[h*2]=VMAX*0.7; a->plan[h*2+1]=0.0;
    }
    a->rng=(uint64_t)semilla; a->gauss_tiene=0;
    return RT_OK;
}

int rt_agente_posicion(HexaRuntime* rt,int i,float px,float py){
    if(!rt)return RT_ERR_ARG;
    if(i<0||i>=rt->cfg.max_agentes||!rt->agentes[i].activo)
        return RT_ERR_AGENTE;
    if(!finito(px)||!finito(py))return RT_ERR_ARG;
    rt->agentes[i].px=px; rt->agentes[i].py=py;
    return RT_OK;
}

int rt_n_agentes_activos(const HexaRuntime* rt){
    return rt?rt->n_activos:0;
}

static uint64_t rng_u64(Agente* a){
    uint64_t z=(a->rng+=0x9E3779B97F4A7C15ULL);
    z=(z^(z>>30))*0xBF58476D1CE4E5B9ULL;
    z=(z^(z>>27))*0x94D049BB133111EBULL;
    return z^(z>>31);
}
static double rng_gauss(Agente* a){
    if(a->gauss_tiene){a->gauss_tiene=0;return a->gauss_reserva;}
    double u1=1.0-(double)(rng_u64(a)>>11)*(1.0/9007199254740992.0);
    double u2=(double)(rng_u64(a)>>11)*(1.0/9007199254740992.0);
    double r=sqrt(-2.0*log(u1));
    double t=2.0*3.14159265358979323846*u2;
    a->gauss_reserva=r*sin(t); a->gauss_tiene=1;
    return r*cos(t);
}

static void decidir_uno(HexaRuntime* rt,Agente* a,float* out){
    int K=rt->cfg.K, H=rt->cfg.H;
    for(int k=0;k<K;k++)for(int h=0;h<H;h++){
        double ax=a->plan[h*2]+rng_gauss(a)*rt->cfg.sigma_a;
        double ay=a->plan[h*2+1]+rng_gauss(a)*rt->cfg.sigma_a;
        if(k==0){ax=a->plan[h*2];ay=a->plan[h*2+1];}
        double n=hypot(ax,ay);
        double esc=VMAX/(n+1e-12); if(esc>1.0)esc=1.0;
        a->seq[(k*H+h)*2]=ax*esc;
        a->seq[(k*H+h)*2+1]=ay*esc;
    }
    /* Margen con cautela por RMSE medido segun n de obstaculos. */
    double rmse=rt->nobs<=1?0.099:(rt->nobs==2?0.255:0.362);
    double margen=0.02+rt->cfg.coef_cautela*rmse;
    double coste_min=0.0;
    for(int k=0;k<K;k++){
        double cx=a->px, cy=a->py, coste=0.0, dmin_obj=9.0;
        for(int h=0;h<H;h++){
            float vx=muestra(rt,rt->cvx,(float)cx,(float)cy);
            float vy=muestra(rt,rt->cvy,(float)cx,(float)cy);
            double ax=a->seq[(k*H+h)*2], ay=a->seq[(k*H+h)*2+1];
            cx+=DT*(ax+DRAG*vx); cy+=DT*(ay+DRAG*vy);
            double d=rt_sdf(rt,(float)cx,(float)cy);
            double dg=hypot(cx-a->fx,cy-a->fy);
            if(dg<dmin_obj)dmin_obj=dg;
            coste+=0.01*dg+0.002*(ax*ax+ay*ay);
            if(dg>0.10)coste+=0.05;
            if(d<R_AG+margen)coste+=50.0*(R_AG+margen+0.08-d);
            if(rt->cfg.identidad_radio>0){
                double did=hypot(cx-rt->cfg.identidad_x,
                                 cy-rt->cfg.identidad_y)
                           -rt->cfg.identidad_radio;
                if(did<margen)coste+=50.0*(margen+0.08-did);
            }
            if(fabs(cx)>0.98)coste+=5.0;
            if(fabs(cy)>0.98)coste+=5.0;
        }
        coste+=dmin_obj+0.3*hypot(cx-a->fx,cy-a->fy);
        a->coste[k]=coste;
        if(k==0||coste<coste_min)coste_min=coste;
    }
    double suma_w=0.0;
    /* Pesos en seq no; se reutiliza coste como peso tras el min. */
    for(int k=0;k<K;k++){
        a->coste[k]=exp(-(a->coste[k]-coste_min)/rt->cfg.temperatura);
        suma_w+=a->coste[k];
    }
    /* Nuevo plan en la primera secuencia (ya no hace falta). */
    double* nuevo=a->seq;
    for(int h=0;h<H*2;h++)nuevo[h]=0.0;
    for(int k=0;k<K;k++){
        double w=a->coste[k]/suma_w;
        for(int h=0;h<H*2;h++)
            nuevo[h]+=w*a->seq[(size_t)k*H*2+h];
    }
    memcpy(a->plan,nuevo,sizeof(double)*H*2);
    out[0]=(float)a->plan[0]; out[1]=(float)a->plan[1];
    memmove(&a->plan[0],&a->plan[2],sizeof(double)*2*(H-1));
    a->plan[(H-1)*2]=a->plan[(H-2)*2];
    a->plan[(H-1)*2+1]=a->plan[(H-2)*2+1];
}

int rt_decidir(HexaRuntime* rt,float* acciones){
    if(!rt||!acciones)return RT_ERR_ARG;
    if(!rt->hay_escena)return RT_ERR_ESCENA;
    /* Indices de activos en orden; salida compacta. El barrido
       previo es O(max_agentes) y sin asignaciones. */
#pragma omp parallel for schedule(static)
    for(int i=0;i<rt->cfg.max_agentes;i++){
        if(!rt->agentes[i].activo)continue;
        /* Posicion en la salida: numero de activos antes de i.
           Con max_agentes grande y pocos activos esto es O(N^2)
           en el peor caso; para el uso previsto (activos ~ max)
           es despreciable frente a K*H rollouts. */
        int pos=0;
        for(int j=0;j<i;j++)if(rt->agentes[j].activo)pos++;
        decidir_uno(rt,&rt->agentes[i],acciones+pos*2);
    }
    return rt->n_activos;
}
