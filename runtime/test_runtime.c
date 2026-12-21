/* Tests del runtime unificado int8 multiagente.
   Autor: Didac (2026-12-21). Uso: ./test_runtime [pesos_hxq8] */
#include "hexatitan_runtime.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fallos=0;
#define CHECK(cond,nombre) do{ \
    printf("%s %s\n",(cond)?"ok  ":"FALLO",nombre); \
    if(!(cond))fallos++; }while(0)
int main(int argc,char** argv){
    const char* pesos=argc>1?argv[1]:"../weights/hexa_qat_int8_hxq8.bin";
    int err=0;
    RtConfig cfg=rt_config_defecto(64);
    HexaRuntime* rt=rt_crear(pesos,&cfg,&err);
    CHECK(rt!=NULL&&err==RT_OK,"crear con pesos HXQ8");
    if(!rt)return 1;
    float acc[128];
    CHECK(rt_decidir(rt,acc)==RT_ERR_ESCENA,"decidir sin escena da error");
    float vx,vy;
    CHECK(rt_campo(rt,0,0,&vx,&vy)==RT_ERR_ESCENA,"campo sin escena da error");
    RtObstaculo obs[2]={{-0.15f,0.05f,0.16f,0.28f,0.25f,0,0,1},
                        {0.35f,-0.15f,0.18f,0.18f,0,0,0,0}};
    CHECK(rt_fijar_escena(rt,obs,2,200,0.7f)==RT_OK,"fijar escena 2 obstaculos");
    RtObstaculo malo={0,0,-1,1,0,0,0,0};
    CHECK(rt_fijar_escena(rt,&malo,1,200,0)==RT_ERR_ARG,
          "obstaculo invalido rechazado");
    CHECK(rt_campo(rt,-0.9f,0,&vx,&vy)==RT_OK&&vx>0.5f&&vx<1.5f,
          "campo de entrada razonable");
    float vx2,vy2;
    rt_campo(rt,0.35f,-0.15f,&vx2,&vy2);
    CHECK(rt_sdf(rt,0.35f,-0.15f)<-0.17f,"SDF dentro del circulo");
    CHECK(rt_agente_fijar(rt,64,0,0,1,0,1)==RT_ERR_AGENTE,
          "agente fuera de rango rechazado");
    CHECK(rt_agente_fijar(rt,0,NAN,0,1,0,1)==RT_ERR_ARG,
          "posicion NaN rechazada");
    for(int i=0;i<32;i++)
        rt_agente_fijar(rt,i,-0.85f,-0.8f+1.6f*i/31,0.85f,
                        0.8f-1.6f*i/31,1000+i);
    CHECK(rt_n_agentes_activos(rt)==32,"32 agentes activos");
    int n=rt_decidir(rt,acc);
    CHECK(n==32,"ronda decide 32");
    int normas_ok=1, finitos=1;
    for(int i=0;i<32;i++){
        double norma=hypot(acc[i*2],acc[i*2+1]);
        if(norma>0.9+1e-6)normas_ok=0;
        if(!isfinite(acc[i*2])||!isfinite(acc[i*2+1]))finitos=0;
    }
    CHECK(normas_ok,"|a|<=0.9 en todos");
    CHECK(finitos,"acciones finitas");
    /* Determinismo: mismo runtime reconstruido, mismas semillas,
       mismas acciones (independiente de hilos). */
    for(int i=0;i<32;i++)
        rt_agente_fijar(rt,i,-0.85f,-0.8f+1.6f*i/31,0.85f,
                        0.8f-1.6f*i/31,1000+i);
    HexaRuntime* rt2=rt_crear(pesos,&cfg,&err);
    rt_fijar_escena(rt2,obs,2,200,0.7f);
    for(int i=0;i<32;i++)
        rt_agente_fijar(rt2,i,-0.85f,-0.8f+1.6f*i/31,0.85f,
                        0.8f-1.6f*i/31,1000+i);
    float acc2[128];
    int igual=1;
    for(int r=0;r<20;r++){
        rt_decidir(rt,acc); rt_decidir(rt2,acc2);
        if(memcmp(acc,acc2,sizeof(float)*64)!=0)igual=0;
    }
    CHECK(igual,"determinismo 20 rondas misma semilla");
    rt_destruir(rt2);
    /* Identidad+cautela: crea y decide sin romperse. */
    RtConfig cfgm=rt_config_defecto(8);
    cfgm.identidad_x=0;cfgm.identidad_y=0;cfgm.identidad_radio=0.16f;
    cfgm.coef_cautela=0.30f;
    HexaRuntime* rtm=rt_crear(pesos,&cfgm,&err);
    rt_fijar_escena(rtm,obs,2,200,0.7f);
    rt_agente_fijar(rtm,0,-0.85f,0,0.85f,0,7);
    float accm[2];
    CHECK(rt_decidir(rtm,accm)==1&&isfinite(accm[0]),
          "identidad+cautela decide");
    rt_destruir(rtm);
    /* Escena vacia y obstaculo movil (Galileo). */
    CHECK(rt_fijar_escena(rt,NULL,0,200,0)==RT_OK,"escena vacia");
    RtObstaculo movil={0,0,0.2f,0.2f,0,0.3f,0.2f,0};
    CHECK(rt_fijar_escena(rt,&movil,1,200,0)==RT_OK,"obstaculo movil");
    rt_campo(rt,-0.9f,0,&vx,&vy);
    CHECK(isfinite(vx)&&isfinite(vy),"campo movil finito");
    rt_destruir(rt);
    rt_destruir(NULL);
    printf(fallos?"%d FALLOS\n":"TODOS OK\n",fallos);
    return fallos?1:0;
}
