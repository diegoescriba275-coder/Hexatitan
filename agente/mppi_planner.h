/* MPPI en C contra libhexatitan real.
 * Autor: Didac (2026-12-21). Nada publicado.
 *
 * Replica la clase MPPI y coste_rollout de experimento3.py:
 * K=64 secuencias, H=8, sigma_a=0,35, temperatura=0,05, plan inicial
 * (0,7*VMAX, 0), seq[0] = plan sin ruido, recorte de cada accion a
 * VMAX=0,9, pesos exp(-(coste-min)/temp) y warm start desplazando
 * el plan un paso tras cada decision.
 *
 * El RNG gaussiano es propio (splitmix64 + Box-Muller con semilla);
 * su secuencia difiere de la de numpy, asi que los resultados no
 * seran identicos a los de la version Python aunque el algoritmo
 * y el coste sean los mismos.
 */
#ifndef MPPI_PLANNER_H
#define MPPI_PLANNER_H

#include "../../../include/fluido.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MPPI_K 64
#define MPPI_H 8

typedef struct MppiPlanner MppiPlanner;

/* Crea el planificador cargando los pesos de HexaTitan (rejilla 64,
 * como hex_preparar en experimento.py). NULL si no cargan. */
MppiPlanner* mppi_crear(const char* pesos_hexabrain);
void mppi_destruir(MppiPlanner* m);

/* Prepara la escena: guarda los obstaculos (para la SDF exacta del
 * rollout), los pasa con fluido_obstaculos_ex, fija Re y hace un
 * fluido_paso(1/60), que es quien calcula la rejilla de velocidad.
 * Devuelve 1 si ok, 0 si los argumentos no valen. */
int mppi_preparar(MppiPlanner* m, const FluidoObstaculoEx* obs, int n, float re);

/* Reinicia plan y RNG para un episodio nuevo con la semilla dada. */
void mppi_reiniciar(MppiPlanner* m, unsigned long long semilla);

/* Una decision MPPI desde la posicion observada p hacia fin.
 * La accion devuelta cumple |a| <= VMAX (0,9). */
void mppi_accion(MppiPlanner* m, float px, float py, float fx, float fy,
                 float* ax_out, float* ay_out);

#ifdef __cplusplus
}
#endif
#endif
