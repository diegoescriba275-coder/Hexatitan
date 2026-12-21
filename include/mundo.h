#ifndef MUNDO_H
#define MUNDO_H
/* HexaTitan mundo abierto: rejilla de parches locales del motor.
   Solo se simulan los parches cercanos al jugador; el coste crece
   con lo visible, no con el tamano del mapa. Coordenadas de mundo:
   cada parche cubre tam x tam unidades, origen en (0,0). */
#include "fluido.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Mundo Mundo;
Mundo* mundo_crear(const char* pesos, int parches_x, int parches_y, float tam_parche);
void   mundo_destruir(Mundo* m);
void   mundo_obstaculos_vel(Mundo* m, const FluidoObstaculoVel* obs, int n);
/* 0.10: rectangulos / mezcla en coordenadas de mundo; ax/ay en
   unidades de mundo, se escalan a coordenadas locales del parche. */
void   mundo_obstaculos_rect(Mundo* m, const FluidoObstaculoRect* obs, int n);
void   mundo_obstaculos_ex(Mundo* m, const FluidoObstaculoEx* obs, int n);
void   mundo_emitir(Mundo* m, float x, float y, float radio, float cantidad);
void   mundo_emitir_por_segundo(Mundo* m, float x, float y, float radio, float cantidad_por_segundo, float dt);
void   mundo_paso(Mundo* m, float dt, float jugador_x, float jugador_y, float radio_activo);
/* Presupuesto: maximo de parches simulados cada fotograma (0=sin limite,
   defecto 8). Los cercanos van siempre; el anillo exterior alterna
   fotogramas con dt doble. */
void   mundo_presupuesto(Mundo* m, int max_parches);
int    mundo_parches_activos(Mundo* m); /* simulados este fotograma */
int    mundo_parches_en_radio(Mundo* m); /* candidatos estables en el radio */
float  mundo_humo(Mundo* m, float x, float y);
void   mundo_velocidad(Mundo* m, float x, float y, float* vx, float* vy);
void   mundo_render_rgba(Mundo* m, unsigned char* rgba, int ancho, int alto);
#ifdef __cplusplus
}
#endif
#endif
