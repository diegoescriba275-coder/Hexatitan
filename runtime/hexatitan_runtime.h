/* Runtime unificado int8 multiagente de HexaTitan.
   Autor: Didac (2026-12-21). Nada publicado.
   Una sola libreria C: la escena se fija una vez, el campo int8
   (HexaBrain v3 QAT, formato HXQ8 de chip/hexa_int8.h) se evalua
   una vez en rejilla y se cachea compartido, y N agentes MPPI
   (K=64, H=8 por defecto) deciden en paralelo sobre ese campo,
   sin asignaciones por paso. Identidad y cautela opcionales del
   nucleo metacognitivo entran en el coste del rollout.
   No toca el motor 0.14 ni sus pesos: carpeta aparte en
   docs/referencias/runtime/, dependencia de inferencia en
   ../chip/hexa_int8.{h,c} (intercambiable tras esta API). */
#ifndef HEXATITAN_RUNTIME_H
#define HEXATITAN_RUNTIME_H
#ifdef __cplusplus
extern "C" {
#endif

typedef struct HexaRuntime HexaRuntime;

/* Obstaculo: tipo 0 circulo (ax=ay=radio), tipo 1 rectangulo de
   semianchos ax/ay girado angulo. vx/vy: velocidad (Galileo). */
typedef struct { float cx, cy, ax, ay, angulo, vx, vy; int tipo; }
    RtObstaculo;

typedef enum {
    RT_OK = 0,
    RT_ERR_ARG = -1,      /* argumento invalido / no finito */
    RT_ERR_PESOS = -2,    /* no cargan los pesos HXQ8 */
    RT_ERR_MEMORIA = -3,  /* sin memoria */
    RT_ERR_ESCENA = -4,   /* decidir/campo sin escena fijada */
    RT_ERR_AGENTE = -5    /* indice de agente fuera de rango */
} RtError;

typedef struct {
    int rejilla;          /* campo cacheado, 16..256 (def. 64) */
    int max_agentes;      /* 1..4096 */
    int K, H;             /* MPPI: secuencias y horizonte (64, 8) */
    float sigma_a;        /* ruido de accion (0.35) */
    float temperatura;    /* softmax MPPI (0.05) */
    /* Identidad (metacognitivo): zona circular prohibida en el
       coste, no altera el viento. radio<=0 la desactiva. */
    float identidad_x, identidad_y, identidad_radio;
    /* Cautela: margen = 0.02 + coef_cautela * RMSE_campo(nobs),
       RMSE medido 0.099/0.255/0.362 para 1/2/3 obstaculos.
       coef 0 = sin cautela (margen fijo 0.02), 0.30 = meta. */
    float coef_cautela;
} RtConfig;

/* Configuracion por defecto (K=64, H=8, sin identidad/cautela). */
RtConfig rt_config_defecto(int max_agentes);

/* Crea el runtime cargando pesos HXQ8. NULL si falla; si err no
   es NULL recibe el codigo. Reserva todo el espacio de agentes:
   decidir no asigna memoria. */
HexaRuntime* rt_crear(const char* pesos_hxq8, const RtConfig* cfg,
                      int* err);
void rt_destruir(HexaRuntime* rt);

/* Fija la escena y evalua/cachea el campo int8 compartido
   (Galileo + mezcla SDF tau=0.15 como el motor 0.12+).
   Re en [20,500] recortado; t fase temporal sin(2t).
   Devuelve RT_OK o error; la escena anterior queda intacta si
   los argumentos no valen. */
int rt_fijar_escena(HexaRuntime* rt, const RtObstaculo* obs, int n,
                    float re, float t);

/* Campo cacheado en un punto (bilineal) y SDF exacta de la
   escena. RT_ERR_ESCENA si aun no hay escena. */
int rt_campo(const HexaRuntime* rt, float x, float y,
             float* vx, float* vy);
float rt_sdf(const HexaRuntime* rt, float x, float y);

/* Coloca/reinicia un agente: posicion, objetivo y semilla RNG.
   Plan inicial (0.7*VMAX, 0) como el MPPI medido. */
int rt_agente_fijar(HexaRuntime* rt, int i, float px, float py,
                    float fx, float fy, unsigned long long semilla);
/* Actualiza solo la posicion observada (ruido de sensores fuera). */
int rt_agente_posicion(HexaRuntime* rt, int i, float px, float py);
int rt_n_agentes_activos(const HexaRuntime* rt);

/* Una ronda de decisiones: todos los agentes activos deciden a
   la vez sobre el campo cacheado (OpenMP si se compila con
   -fopenmp; determinista por agente con su semilla sea cual sea
   el numero de hilos). acciones: [n_activos][2], |a|<=0.9.
   Sin asignaciones. Devuelve n_activos o error (<0). */
int rt_decidir(HexaRuntime* rt, float* acciones);

#ifdef __cplusplus
}
#endif
#endif
