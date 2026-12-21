#include "../include/fluido.h"
#include "../include/mundo.h"
#include "../include/capas.h"
#include "../include/volumen.h"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
static int fallos=0;
#define CHECK(c,n) do{printf("%s %s\n",(c)?"OK  ":"FALLO",n); if(!(c))fallos++;}while(0)
int main(void){
    Fluido* f=fluido_crear("weights/hexa_weights_7d.bin",64);
    CHECK(f!=NULL,"carga de pesos");
    if(!f) return 1;
    FluidoObstaculo obs[2]={{0.0f,0.1f,0.25f},{0.45f,-0.3f,0.18f}};
    fluido_obstaculos(f,obs,2); fluido_reynolds(f,100.0f);
    float masa0=0,masa1=0; int finitos=1, dentro=0;
    for(int paso=0;paso<300;paso++){
        fluido_emitir(f,-0.85f,0.0f,0.12f,0.6f);
        fluido_paso(f,1.0f/60.0f);
    }
    for(int i=0;i<64;i++)for(int j=0;j<64;j++){
        float x=-1+2.0f*i/63, y=-1+2.0f*j/63;
        float h=fluido_humo(f,x,y); masa1+=h;
        if(!isfinite(h)) finitos=0;
        for(int o=0;o<2;o++){float dx=x-obs[o].cx,dy=y-obs[o].cy;
            if(dx*dx+dy*dy<obs[o].radius*obs[o].radius*0.64f && h>0.01f) dentro++;}
    }
    (void)masa0;
    CHECK(finitos,"humo finito tras 300 fotogramas");
    CHECK(masa1>1.0f && masa1<4000.0f,"masa de humo acotada y presente");
    CHECK(dentro==0,"sin humo dentro de obstaculos");
    float vx,vy; fluido_velocidad(f,-0.9f,0.0f,&vx,&vy);
    CHECK(vx>0.3f,"velocidad de entrada positiva");
    unsigned char rgba[64*64*4]; fluido_render_rgba(f,rgba,64,64);
    int algo=0; for(int i=0;i<64*64*4;i++) if(rgba[i]>10) algo=1;
    CHECK(algo,"render RGBA no vacio");
    /* 0.3: velocidad del obstaculo (Galileo + rotacion) */
    FluidoObstaculoVel ov[1]={{0.0f,0.0f,0.2f,0.0f,0.5f}};
    fluido_obstaculos_vel(f,ov,1);
    fluido_paso(f,1.0f/60.0f);
    float ivx,ivy; fluido_velocidad(f,0.0f,0.0f,&ivx,&ivy);
    CHECK(ivy>0.25f,"dentro del obstaculo el fluido se mueve con el");
    float fvx,fvy; fluido_velocidad(f,-0.95f,-0.9f,&fvx,&fvy);
    CHECK(fvx>0.6f && fvy>-0.35f && fvy<0.35f,"campo lejano sigue siendo (1,0)");
    float wvx,wvy; fluido_velocidad(f,0.45f,-0.25f,&wvx,&wvy);
    printf("info estela inclinada vx=%.3f vy=%.3f\n",wvx,wvy);
    CHECK(wvx<0.45f,"estela presente tras obstaculo movil");
    fluido_destruir(f);
    /* 0.4: parches de mundo abierto */
    Mundo* mu=mundo_crear("weights/hexa_weights_7d.bin",8,8,2.0f);
    FluidoObstaculoVel mo[1]={{3.0f,3.0f,0.35f,0.0f,0.0f}};
    mundo_obstaculos_vel(mu,mo,1);
    for(int i=0;i<120;i++){mundo_paso(mu,1.0f/60.0f,3.0f,3.0f,4.5f);
        mundo_emitir(mu,1.8f,3.0f,0.25f,0.8f);}
    int act=mundo_parches_activos(mu);
    printf("info parches activos=%d de 64\n",act);
    CHECK(act>0 && act<64,"solo parches cercanos activos");
    CHECK(mundo_humo(mu,2.2f,3.0f)>0.001f,"humo presente en el mundo");
    CHECK(mundo_humo(mu,15.0f,15.0f)==0.0f,"lejos del jugador no se simula");
    mundo_destruir(mu);
    /* 0.9/0.10/0.11: cargador acepta HXLR v3 (defecto, 13 entradas),
       HXLR v2 (0.10), HXLR v1 (0.9.1) y denso historico. El campo
       actual ya no es una aproximacion del denso 0.8 (reentrenado
       con rectangulos, bloques grandes girados y mas epocas), asi
       que se comprueba carga y cordura del campo, no paridad. */
    Fluido* fl=fluido_crear("weights/hexa_weights_7d.bin",64);
    Fluido* fd=fluido_crear("weights/hexa_weights_0.8.0.bin",64);
    Fluido* fv1=fluido_crear("weights/hexa_weights_0.9.1.bin",64);
    Fluido* fv2=fluido_crear("weights/hexa_weights_0.10.0.bin",64);
    Fluido* fr8=fluido_crear("weights/hexa_weights_rect8.bin",64);
    CHECK(fl!=NULL && fd!=NULL && fv1!=NULL && fv2!=NULL && fr8!=NULL,
          "carga de pesos HXLR v3, v2, v1, rango 8 y densos");
    if(fv1)fluido_destruir(fv1);
    if(fv2)fluido_destruir(fv2);
    if(fr8)fluido_destruir(fr8);
    if(fl && fd){
        FluidoObstaculoVel o1[1]={{0.0f,0.1f,0.25f,0.0f,0.0f}};
        fluido_obstaculos_vel(fl,o1,1); fluido_obstaculos_vel(fd,o1,1);
        fluido_reynolds(fl,100.0f); fluido_reynolds(fd,100.0f);
        fluido_paso(fl,1.0f/60.0f); fluido_paso(fd,1.0f/60.0f);
        double se=0; int np=0;
        for(int i=0;i<64;i++)for(int j=0;j<64;j++){
            float x=-1+2.0f*i/63, y=-1+2.0f*j/63, ax,ay,bx,by;
            fluido_velocidad(fl,x,y,&ax,&ay); fluido_velocidad(fd,x,y,&bx,&by);
            se+=(ax-bx)*(ax-bx)+(ay-by)*(ay-by); np++;
        }
        double rms=sqrt(se/np);
        printf("info diferencia campo v3 vs denso 0.8 RMS=%.4f\n",rms);
        CHECK(rms<0.15,"campo v3 cuerdo frente al denso 0.8");
    }
    if(fl)fluido_destruir(fl);
    if(fd)fluido_destruir(fd);
    /* 0.9.1: invarianza del transporte frente a dt (misma escena,
       mismo tiempo total 2 s, emisor con tasa por segundo constante) */
    {
        float dts[3]={1.0f/30,1.0f/60,1.0f/120};
        double masas[3],areas[3];
        for(int d=0;d<3;d++){
            Fluido* fi=fluido_crear("weights/hexa_weights_7d.bin",64);
            FluidoObstaculo oi[1]={{0.0f,0.1f,0.25f}};
            fluido_obstaculos(fi,oi,1); fluido_reynolds(fi,100.0f);
            int pasos=(int)lround(2.0/dts[d]);
            for(int s=0;s<pasos;s++){
                fluido_emitir(fi,-0.85f,0.0f,0.12f,0.6f*dts[d]*60.0f);
                fluido_paso(fi,dts[d]);
            }
            double masa=0; long sobre=0;
            for(int i=0;i<128;i++)for(int j=0;j<128;j++){
                float h=fluido_humo(fi,-1+2.0f*i/127,-1+2.0f*j/127);
                if(h>0)masa+=h;
                if(h>0.05f)sobre++;
            }
            masas[d]=masa; areas[d]=(double)sobre/(128*128);
            fluido_destruir(fi);
        }
        printf("info invarianza dt masa=%.1f/%.1f/%.1f area=%.3f/%.3f/%.3f\n",
               masas[0],masas[1],masas[2],areas[0],areas[1],areas[2]);
        int ok=1;
        for(int d=0;d<3;d++){
            if(fabs(masas[d]/masas[1]-1.0)>0.12)ok=0;
            if(fabs(areas[d]/areas[1]-1.0)>0.15)ok=0;
        }
        CHECK(ok,"transporte invariante frente a dt 1/30-1/120");
    }
    /* 0.10: obstaculos rectangulares (edificio + placa girada) */
    {
        Fluido* fr=fluido_crear("weights/hexa_weights_7d.bin",64);
        CHECK(fr!=NULL,"carga de pesos para rectangulos");
        if(fr){
            FluidoObstaculoRect edificio[1]={{-0.05f,-0.05f,0.18f,0.30f,0.0f,0.0f,0.0f}};
            fluido_obstaculos_rect(fr,edificio,1);
            fluido_reynolds(fr,100.0f);
            for(int paso=0;paso<300;paso++){
                fluido_emitir(fr,-0.85f,0.0f,0.12f,0.6f);
                fluido_paso(fr,1.0f/60.0f);
            }
            int dentro_r=0; float masa_r=0;
            for(int i=0;i<64;i++)for(int j=0;j<64;j++){
                float x=-1+2.0f*i/63, y=-1+2.0f*j/63;
                float h=fluido_humo(fr,x,y); masa_r+=h;
                if(fabsf(x+0.05f)<0.15f && fabsf(y+0.05f)<0.27f && h>0.01f) dentro_r++;
            }
            CHECK(dentro_r==0,"sin humo dentro del edificio rectangular");
            CHECK(masa_r>1.0f,"humo presente con edificio");
            float wvx,wvy; fluido_velocidad(fr,0.45f,-0.05f,&wvx,&wvy);
            printf("info estela edificio vx=%.3f vy=%.3f\n",wvx,wvy);
            CHECK(wvx<0.45f,"estela presente tras el edificio");
            /* particulas: proyeccion dura rectangular, 0 penetraciones */
            float px[512],py[512];
            for(int i=0;i<512;i++){px[i]=-0.9f+1.8f*(i%32)/31;py[i]=-0.9f+1.8f*(i/32)/15;}
            long pen=0;
            for(int paso=0;paso<120;paso++){
                fluido_paso(fr,1.0f/60.0f);
                fluido_particulas(fr,px,py,512,1.0f/60.0f);
                for(int i=0;i<512;i++)
                    if(fabsf(px[i]+0.05f)<0.18f-1e-6f && fabsf(py[i]+0.05f)<0.30f-1e-6f) pen++;
            }
            printf("info penetraciones particulas edificio=%ld\n",pen);
            CHECK(pen==0,"0 penetraciones de particulas en el edificio");
            /* edificio movil en y: dentro se mueve con el (Galileo) */
            FluidoObstaculoRect movil[1]={{0.0f,0.0f,0.18f,0.28f,0.0f,0.0f,0.5f}};
            fluido_obstaculos_rect(fr,movil,1);
            fluido_paso(fr,1.0f/60.0f);
            float ivx,ivy; fluido_velocidad(fr,0.0f,0.0f,&ivx,&ivy);
            printf("info interior edificio movil vx=%.3f vy=%.3f\n",ivx,ivy);
            CHECK(ivy>0.2f,"dentro del edificio movil el fluido se mueve con el");
            fluido_destruir(fr);
        }
        /* mundo abierto con edificio en coordenadas de mundo */
        Mundo* mr=mundo_crear("weights/hexa_weights_7d.bin",8,8,2.0f);
        FluidoObstaculoRect ed[1]={{3.0f,3.0f,0.4f,0.7f,0.0f,0.0f,0.0f}};
        mundo_obstaculos_rect(mr,ed,1);
        for(int i=0;i<120;i++){mundo_paso(mr,1.0f/60.0f,3.0f,3.0f,4.5f);
            mundo_emitir(mr,1.8f,3.0f,0.25f,0.8f);}
        CHECK(mundo_humo(mr,2.2f,3.0f)>0.001f,"humo presente en mundo con edificio");
        CHECK(mundo_humo(mr,3.0f,3.0f)<0.01f,"sin humo dentro del edificio en mundo");
        mundo_destruir(mr);
        /* 0.11: bloque grande girado (config tipo rect2): la estela
           media tras el bloque debe ser negativa (en 0.10 salia con
           signo cambiado) y el campo finito. */
        Fluido* fg=fluido_crear("weights/hexa_weights_7d.bin",64);
        CHECK(fg!=NULL,"carga de pesos para bloque grande girado");
        if(fg){
            FluidoObstaculoRect bloque[1]={{-0.10f,-0.20f,0.25f,0.30f,-0.57f,0.0f,0.0f}};
            fluido_obstaculos_rect(fg,bloque,1);
            fluido_reynolds(fg,100.0f);
            fluido_paso(fg,1.0f/60.0f);
            double suma=0; int np=0, finitos=1;
            for(int i=0;i<64;i++)for(int j=0;j<64;j++){
                float x=-1+2.0f*i/63, y=-1+2.0f*j/63, vx,vy;
                fluido_velocidad(fg,x,y,&vx,&vy);
                if(!isfinite(vx)||!isfinite(vy))finitos=0;
                if(x>0.35f && x<0.95f && y>-0.55f && y<0.15f){suma+=vx;np++;}
            }
            double estela=suma/np;
            printf("info estela bloque grande girado vx=%.3f\n",estela);
            CHECK(finitos && estela<0.0,
                  "estela negativa tras bloque grande girado");
            fluido_destruir(fg);
        }
    }
    /* 0.12: emision por segundo, guardas, mezcla 2 obstaculos, masa
       entre rejillas y capas con rectangulos declarados en capas.h */
    {
        Fluido* fa=fluido_crear("weights/hexa_weights_7d.bin",64);
        Fluido* fb=fluido_crear("weights/hexa_weights_7d.bin",64);
        fluido_emitir(fa,-0.5f,0.0f,0.15f,0.6f);
        fluido_emitir_por_segundo(fb,-0.5f,0.0f,0.15f,36.0f,1.0f/60.0f);
        float ha=fluido_humo(fa,-0.5f,0.0f), hb=fluido_humo(fb,-0.5f,0.0f);
        printf("info emision por segundo ha=%.4f hb=%.4f\n",ha,hb);
        CHECK(fabsf(ha-hb)<1e-5f,"emision por segundo equivale a por llamada x dt");
        fluido_destruir(fa); fluido_destruir(fb);
        CHECK(fluido_crear(NULL,64)==NULL && fluido_crear("weights/hexa_weights_7d.bin",0)==NULL
              && mundo_crear(NULL,8,8,2.0f)==NULL && mundo_crear("x",0,8,2.0f)==NULL
              && capas_crear("x",8,8,2.0f,0,1.5f)==NULL,
              "guardas NULL/parametros invalidos en crear");
        Fluido* fg2=fluido_crear("weights/hexa_weights_7d.bin",64);
        FluidoObstaculoRect dos[2]={{-0.35f,0.3f,0.22f,0.20f,-0.5f,0,0},
                                    {0.20f,-0.3f,0.22f,0.20f,0.5f,0,0}};
        fluido_obstaculos_rect(fg2,dos,2); fluido_reynolds(fg2,80.0f);
        for(int paso=0;paso<120;paso++){
            fluido_emitir_por_segundo(fg2,-0.85f,0.0f,0.12f,36.0f,1.0f/60.0f);
            fluido_paso(fg2,1.0f/60.0f);
        }
        int fin2=1; float dentro2=0;
        for(int i=0;i<64;i++)for(int j=0;j<64;j++){
            float x=-1+2.0f*i/63, y=-1+2.0f*j/63, vx,vy;
            fluido_velocidad(fg2,x,y,&vx,&vy);
            if(!isfinite(vx)||!isfinite(vy))fin2=0;
        }
        dentro2=fluido_humo(fg2,-0.35f,0.3f)+fluido_humo(fg2,0.20f,-0.3f);
        CHECK(fin2 && dentro2<0.01f,"mezcla 2 obstaculos: campo finito, sin humo dentro");
        unsigned char mini[4]; fluido_render_rgba(fg2,mini,1,1);
        fluido_obstaculos_rect(fg2,dos,-1); /* limpia sin crash */
        fluido_paso(fg2,1.0f/60.0f);
        CHECK(1,"render 1x1 y n negativo no rompen");
        fluido_destruir(fg2);
        /* masa entre rejillas con calibracion de emision (0.12) */
        double masas_g[2]; int Gs[2]={64,128};
        for(int gi=0;gi<2;gi++){
            Fluido* fm=fluido_crear("weights/hexa_weights_7d.bin",Gs[gi]);
            FluidoObstaculo om[1]={{0.0f,0.1f,0.25f}};
            fluido_obstaculos(fm,om,1); fluido_reynolds(fm,100.0f);
            for(int paso=0;paso<300;paso++){
                fluido_emitir_por_segundo(fm,-0.85f,0.0f,0.12f,36.0f,1.0f/60.0f);
                fluido_paso(fm,1.0f/60.0f);
            }
            double masa=0;
            for(int i=0;i<128;i++)for(int j=0;j<128;j++){
                float h=fluido_humo(fm,-1+2.0f*i/127,-1+2.0f*j/127);
                if(h>0)masa+=h;
            }
            masas_g[gi]=masa/(128*128)*4.0;
            fluido_destruir(fm);
        }
        printf("info masa rejilla64=%.4f rejilla128=%.4f\n",masas_g[0],masas_g[1]);
        CHECK(fabs(masas_g[1]/masas_g[0]-1.0)<0.10,
              "masa de humo entre rejillas 64/128 dentro del 10%");
        Capas* cap=capas_crear("weights/hexa_weights_7d.bin",4,4,2.0f,3,1.5f);
        CHECK(cap!=NULL,"capas crear");
        if(cap){
            FluidoObstaculoRect ed[1]={{3.0f,3.0f,0.4f,0.7f,0.0f,0,0}};
            capas_obstaculos_rect(cap,0,ed,1);
            for(int i=0;i<30;i++){
                capas_emitir_por_segundo(cap,2.0f,3.0f,0.5f,0.3f,48.0f,1.0f/60.0f);
                capas_paso(cap,1.0f/60.0f,3.0f,3.0f,4.5f);
            }
            unsigned char* rgba=malloc(64*64*4);
            capas_render_rgba(cap,rgba,64,64);
            capas_render_rgba(cap,rgba,64,64); /* buffer reutilizado */
            int algo2=0; for(int i=0;i<64*64*4;i++) if(rgba[i]>10)algo2=1;
            free(rgba);
            CHECK(algo2 && isfinite(capas_humo(cap,2.2f,3.0f,0.5f)),
                  "capas rect+render reutilizado+emision por segundo");
            capas_destruir(cap);
        }
    }
    /* 0.13: modo volumen 3D (esfera/caja/capsula, mezcla SDF) */
    {
        Volumen* vol=volumen_crear("weights/hexa_weights_3d.bin",32,24,32);
        CHECK(vol!=NULL && volumen_crear(NULL,24,24,24)==NULL
              && volumen_crear("weights/hexa_weights_3d.bin",0,24,24)==NULL,
              "volumen carga pesos HX3D y guardas");
        if(vol){
            printf("info volumen ruta %s paridad %.3g\n",
                   volumen_ruta_simd(vol),volumen_paridad_simd(vol,20000));
            CHECK(volumen_paridad_simd(vol,20000)<1e-4f,
                  "volumen paridad SIMD/escalar");
            VolumenObstaculo ed[1]={{-0.10f,-0.55f,0.0f,0.22f,0.45f,0.25f,
                                     0.25f,0,0,1}};
            volumen_obstaculos(vol,ed,1); volumen_reynolds(vol,100.0f);
            float vx,vy,vz,pr,sdf;
            volumen_velocidad(vol,-0.10f,0.05f,0.0f,&vx,&vy,&vz,&pr,&sdf);
            printf("info tejado vx=%.3f vy=%.3f\n",vx,vy);
            float wx,wy,wz;
            volumen_velocidad(vol,0.45f,-0.55f,0.0f,&wx,&wy,&wz,NULL,NULL);
            printf("info estela 3D vx=%.3f\n",wx);
            CHECK(vy>0.05f && vx>0.7f && wx<0.65f,
                  "volumen flujo sobre tejado y estela 3D");
            VolumenObstaculo cap[1]={{0.25f,-0.58f,0.30f,0.16f,0.42f,0.16f,
                                      -0.3f,0.25f,0.2f,2}};
            volumen_obstaculos(vol,cap,1);
            volumen_velocidad(vol,0.25f,-0.58f,0.30f,&vx,&vy,&vz,&pr,&sdf);
            CHECK(sdf<0 && vx==0 && vy==0 && vz==0,
                  "volumen capsula: proyeccion dura en el interior");
            volumen_obstaculos(vol,NULL,0);
            volumen_velocidad(vol,0.0f,0.0f,0.0f,&vx,&vy,&vz,NULL,NULL);
            int lejano=(vx==1.0f&&vy==0&&vz==0);
            volumen_obstaculos(vol,ed,1);
            volumen_reynolds(vol,300.0f);
            float ax,ay,az; volumen_velocidad(vol,0.45f,-0.55f,0.0f,
                                              &ax,&ay,&az,NULL,NULL);
            volumen_reynolds(vol,100000.0f); /* recorta a 300 */
            float bx,by,bz; volumen_velocidad(vol,0.45f,-0.55f,0.0f,
                                              &bx,&by,&bz,NULL,NULL);
            CHECK(lejano && ax==bx && ay==by && az==bz,
                  "volumen campo lejano sin obstaculos y Re recortado");
            volumen_reynolds(vol,100.0f);
            float xs[3]={-0.5f,0.45f,0.9f},ys[3]={0.0f,-0.55f,0.5f},
                  zs[3]={0.0f,0.0f,-0.5f},lvx[3],lvy[3],lvz[3],lsdf[3];
            volumen_campo_lote(vol,xs,ys,zs,3,lvx,lvy,lvz,NULL,lsdf);
            float px,py,pz,psdf;
            volumen_velocidad(vol,xs[1],ys[1],zs[1],&px,&py,&pz,NULL,&psdf);
            CHECK(fabsf(lvx[1]-px)<1e-6f && fabsf(lsdf[1]-psdf)<1e-6f,
                  "volumen consulta por lote coincide con punto");
            VolumenObstaculo dos[2]={{-0.20f,-0.55f,-0.28f,0.22f,0.45f,0.25f,
                                      0.25f,0,0,1},
                                     {0.25f,-0.58f,0.30f,0.16f,0.42f,0.16f,
                                      -0.3f,0.25f,0.2f,2}};
            volumen_obstaculos(vol,dos,2);
            volumen_actualizar_campo(vol);
            int fin3=1;
            for(int i=0;i<16;i++)for(int j=0;j<12;j++)for(int k=0;k<16;k++){
                float qx,qy,qz;
                volumen_velocidad(vol,-1+2.0f*i/15,-1+2.0f*j/11,
                                  -1+2.0f*k/15,&qx,&qy,&qz,NULL,NULL);
                if(!isfinite(qx)||!isfinite(qy)||!isfinite(qz))fin3=0;
            }
            CHECK(fin3 && volumen_voxeles_banda(vol)>0,
                  "volumen mezcla 2 obstaculos: campo finito con banda");
            for(int paso=0;paso<240;paso++){
                volumen_emitir_por_segundo(vol,-0.85f,-0.80f,0.0f,0.18f,
                                           2.0f,1.0f/60.0f);
                volumen_paso(vol,1.0f/60.0f);
            }
            double masa3=0; int dentro3=0;
            for(int iz=0;iz<32;iz++)for(int iy=0;iy<24;iy++)
            for(int ix=0;ix<32;ix++){
                float x=-1+2.0f*(ix+0.5f)/32,y=-1+2.0f*(iy+0.5f)/24,
                      z=-1+2.0f*(iz+0.5f)/32;
                float h=volumen_humo(vol,x,y,z); masa3+=h;
                if(volumen_sdf(vol,x,y,z)<0 && h>0.01f)dentro3++;
            }
            printf("info humo volumen masa=%.3f dentro=%d\n",masa3,dentro3);
            CHECK(masa3>0.1 && dentro3==0,
                  "volumen humo presente y sin humo dentro del solido");
            unsigned char* corte=malloc(128*64*4);
            volumen_render_corte_rgba(vol,corte,128,64,0,0.0f);
            int algo3=0,gris=0;
            for(int i=0;i<128*64;i++){
                if(corte[i*4]>60)algo3=1;
                if(corte[i*4]==90&&corte[i*4+2]==100)gris=1;
            }
            free(corte);
            CHECK(algo3 && gris,"volumen render de corte con solido");
            /* 0.14: Galileo 3D (obstaculo movil) */
            VolumenObstaculoEx mov[1]={{0.0f,-0.2f,0.0f,0.16f,0.42f,
                0.16f,0,0,0,0.0f,0.0f,0.5f,2}};
            volumen_reynolds(vol,120.0f);
            volumen_obstaculos_ex(vol,mov,1);
            volumen_velocidad(vol,0.0f,-0.2f,0.0f,&vx,&vy,&vz,NULL,&sdf);
            float gx,gy,gz;
            volumen_velocidad(vol,0.5f,-0.2f,-0.35f,&gx,&gy,&gz,NULL,NULL);
            float hx,hy,hz;
            volumen_velocidad(vol,0.5f,-0.2f,0.35f,&hx,&hy,&hz,NULL,NULL);
            printf("info galileo centro vz=%.3f estela z- vx=%.3f vz=%.3f"
                   " z+ vx=%.3f\n",vz,gx,gz,hx);
            CHECK(sdf<0 && vx==0 && vy==0 && vz==0.5f,
                  "galileo 3D: interior se mueve con el obstaculo");
            CHECK(gx<0.2f && gz>0.3f && hx>0.9f,
                  "galileo 3D: estela desplazada contra el movimiento");
            mov[0].vx=0.5f; mov[0].vz=0.0f;
            volumen_obstaculos_ex(vol,mov,1);
            volumen_velocidad(vol,0.5f,-0.2f,0.0f,&gx,&gy,&gz,NULL,NULL);
            mov[0].vx=-0.5f;
            volumen_obstaculos_ex(vol,mov,1);
            volumen_velocidad(vol,0.5f,-0.2f,0.0f,&hx,&hy,&hz,NULL,NULL);
            float lx2,ly2,lz2;
            volumen_velocidad(vol,-0.95f,0.8f,-0.9f,&lx2,&ly2,&lz2,
                              NULL,NULL);
            printf("info galileo estela a favor vx=%.3f en contra"
                   " vx=%.3f lejano vx=%.3f\n",gx,hx,lx2);
            CHECK(gx>0.35f && hx<0.0f && lx2>0.85f && lx2<1.15f,
                  "galileo 3D: estela segun flujo relativo, lejos (1,0,0)");
            /* velocidad cero por la API ex = camino estatico exacto */
            VolumenObstaculo cap2[1]={{0.0f,-0.2f,0.0f,0.16f,0.42f,
                                       0.16f,0,0,0,2}};
            volumen_obstaculos(vol,cap2,1);
            volumen_velocidad(vol,0.5f,-0.2f,0.0f,&gx,&gy,&gz,NULL,NULL);
            mov[0].vx=0.0f;
            volumen_obstaculos_ex(vol,mov,1);
            volumen_velocidad(vol,0.5f,-0.2f,0.0f,&hx,&hy,&hz,NULL,NULL);
            CHECK(gx==hx && gy==hy && gz==hz,
                  "galileo 3D: velocidad cero identica a estatico");
            /* dos moviles con velocidades distintas: mezcla finita */
            VolumenObstaculoEx dosm[2]={
                {-0.25f,-0.55f,-0.25f,0.20f,0.45f,0.22f,0.2f,0,0,
                 0.0f,0.0f,0.4f,1},
                {0.30f,-0.2f,0.30f,0.16f,0.42f,0.16f,0,0.2f,0,
                 -0.4f,0.0f,0.0f,2}};
            volumen_obstaculos_ex(vol,dosm,2);
            volumen_actualizar_campo(vol);
            int fin4=1;
            for(int i=0;i<16;i++)for(int j=0;j<12;j++)for(int k=0;k<16;k++){
                float qx,qy,qz;
                volumen_velocidad(vol,-1+2.0f*i/15,-1+2.0f*j/11,
                                  -1+2.0f*k/15,&qx,&qy,&qz,NULL,NULL);
                if(!isfinite(qx)||!isfinite(qy)||!isfinite(qz))fin4=0;
            }
            volumen_velocidad(vol,-0.25f,-0.55f,-0.25f,&vx,&vy,&vz,
                              NULL,NULL);
            CHECK(fin4 && vz==0.4f && volumen_voxeles_banda(vol)>0,
                  "galileo 3D: mezcla dos moviles finita con banda");
            volumen_destruir(vol);
        }
    }
    printf(fallos?"RESULTADO: %d fallos\n":"RESULTADO: todo OK\n",fallos);
    return fallos?1:0;
}
