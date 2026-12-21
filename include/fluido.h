#ifndef FLUIDO_H
#define FLUIDO_H
/* Motor de fluidos para juegos: HexaBrain (campo de velocidad, Eco)
   + stencil ternario TITAN (transporte/difusion de humo).
   Dominio [-1,1]x[-1,1]. Sin asignaciones por fotograma. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Fluido Fluido;
typedef struct { float cx, cy, radius; } FluidoObstaculo;
typedef struct { float cx, cy, radius, vx, vy; } FluidoObstaculoVel;
/* 0.10: obstaculo rectangular (edificio, muro, placa). Semianchos
   ax/ay, angulo en radianes respecto al eje x. vx/vy velocidad. */
typedef struct { float cx, cy, ax, ay, angulo, vx, vy; } FluidoObstaculoRect;
/* Tipo unificado: tipo 0 = circulo (ax=ay=radio, angulo=0),
   tipo 1 = rectangulo de semianchos ax/ay girado angulo. */
typedef struct { float cx, cy, ax, ay, angulo, vx, vy; int tipo; } FluidoObstaculoEx;

Fluido* fluido_crear(const char* pesos_hexabrain, int rejilla); /* rejilla: 64 o 128 */
void    fluido_destruir(Fluido* f);
void    fluido_obstaculos(Fluido* f, const FluidoObstaculo* obs, int n);
void    fluido_obstaculos_vel(Fluido* f, const FluidoObstaculoVel* obs, int n);
/* Rectangulos y mezcla circulo+rectangulo (0.10). Sustituyen a la
   lista anterior de obstaculos, como fluido_obstaculos*. La velocidad
   entra por Galileo+rotacion: al girar el marco el rectangulo gira
   con el y su angulo efectivo es angulo - angulo_flujo_relativo, que
   es lo que la red v2 recibe como entrada. */
void    fluido_obstaculos_rect(Fluido* f, const FluidoObstaculoRect* obs, int n);
void    fluido_obstaculos_ex(Fluido* f, const FluidoObstaculoEx* obs, int n);
void    fluido_reynolds(Fluido* f, float re);
void    fluido_emitir(Fluido* f, float x, float y, float radio, float cantidad);
/* Emision por segundo (0.12): equivale a fluido_emitir con
   cantidad = cantidad_por_segundo * dt. Usar esta en el bucle de
   juego para que la tasa no dependa del framerate; fluido_emitir
   sigue siendo por llamada. */
void    fluido_emitir_por_segundo(Fluido* f, float x, float y, float radio, float cantidad_por_segundo, float dt);
void    fluido_paso(Fluido* f, float dt);              /* un fotograma, dt en segundos;
                                                          la difusion escala con dt y rejilla */
void    fluido_velocidad(Fluido* f, float x, float y, float* vx, float* vy);
float   fluido_humo(Fluido* f, float x, float y);
void    fluido_fijar_humo(Fluido* f, float x, float y, float valor);
void    fluido_particulas(Fluido* f, float* px, float* py, int n, float dt);
void    fluido_render_rgba(Fluido* f, unsigned char* rgba, int ancho, int alto);
void    fluido_render_sombreado(Fluido* f, unsigned char* rgba, int ancho, int alto);
#ifdef __cplusplus
}
#endif
#endif