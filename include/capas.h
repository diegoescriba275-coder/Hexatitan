#ifndef CAPAS_H
#define CAPAS_H
/* HexaTitan 2.5D: capas horizontales de mundo apiladas en altura.
   Cada capa es un Mundo 2D con su viento; el humo sube por flotacion
   y se mezcla entre capas vecinas. Pensado para humo, niebla y polvo
   en mundos abiertos 3D sin coste volumetrico. */
#include "mundo.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Capas Capas;
Capas* capas_crear(const char* pesos,int parches_x,int parches_y,float tam,int n_capas,float altura_capa);
void   capas_destruir(Capas* c);
void   capas_obstaculos_vel(Capas* c,int capa,const FluidoObstaculoVel* obs,int n);
void   capas_obstaculos_rect(Capas* c,int capa,const FluidoObstaculoRect* obs,int n);
void   capas_obstaculos_ex(Capas* c,int capa,const FluidoObstaculoEx* obs,int n);
void   capas_emitir(Capas* c,float x,float y,float z,float radio,float cantidad);
/* Emision por segundo (0.12): cantidad_por_segundo * dt, para tasa
   constante independiente del framerate. */
void   capas_emitir_por_segundo(Capas* c,float x,float y,float z,float radio,float cantidad_por_segundo,float dt);
void   capas_paso(Capas* c,float dt,float jugador_x,float jugador_y,float radio_activo);
float  capas_humo(Capas* c,float x,float y,float z);
void   capas_render_rgba(Capas* c,unsigned char* rgba,int ancho,int alto);
#ifdef __cplusplus
}
#endif
#endif
