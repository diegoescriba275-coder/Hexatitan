#ifndef VOLUMEN_H
#define VOLUMEN_H
/* HexaTitan 0.14: modo volumen 3D del mismo motor. Autor: Didac.
   HexaBrain3D (MoE Eco Top-1, 20 entradas, fc2 bajo rango 16,
   pesos HX3D fase 2) evalua el campo de velocidad/presion
   alrededor de esfera/caja/capsula con yaw/pitch/roll y un
   transporte semi-lagrangiano estilo TITAN mueve el humo en
   voxeles. Dominio [-1,1]^3 con suelo en y=-1 y flujo de
   entrada uniforme u=1 en +x, como el dataset del prototipo.
   Sin asignaciones por fotograma en el paso estacionario.
   Limites honestos: campo estacionario en el marco de cada
   obstaculo (sin desprendimiento transitorio; Galileo 3D de
   0.14 para obstaculos moviles, ver volumen_obstaculos_ex),
   entrada
   uniforme sin perfil de capa limite, Re nominal 30..300
   (volumen_reynolds recorta a ese rango), multi-obstaculo por
   mezcla ponderada por SDF de los dos mas cercanos (error
   medido 0,158 frente a 0,062 con uno; ver docs/RESULTADOS.md).
   Solo bloquean el humo los obstaculos asignados aqui. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Volumen Volumen;
/* tipo 0 = esfera (ax=ay=az=radio), 1 = caja de semiejes
   ax/ay/az, 2 = capsula de eje local Y (ax=az=radio, ay
   semialtura total). Orientacion: mundo = Ry(yaw) Rz(pitch)
   Rx(roll) local, angulos en radianes. Envolvente entrenada:
   yaw +-0,70, pitch/roll +-0,60 en caja y +-0,70 en capsula;
   fuera de ahi la red extrapola. */
typedef struct {
    float cx, cy, cz, ax, ay, az, yaw, pitch, roll;
    int tipo;
} VolumenObstaculo;
/* Extension 0.14 con velocidad (unidades del motor por segundo;
   el flujo de entrada es u=1): Galileo 3D. En el marco del
   obstaculo el flujo relativo es (1-vx,-vy,-vz); se rota ese
   marco al eje +x que conoce la red fijando la referencia
   vertical (el eje y canonico es la proyeccion de +y mundo,
   sin ambiguedad de roll; si el flujo relativo es casi
   vertical se usa +z como referencia y el suelo deja de ser
   exacto), se escala por su modulo, Re efectivo = Re*modulo
   recortado a 30..300, y se vuelve al laboratorio sumando la
   velocidad del obstaculo. Dentro del solido el fluido se
   mueve con el obstaculo; bajo el suelo, cero. Con velocidad
   horizontal el suelo y=-1 se conserva exacto (rotacion sobre
   Y); con componente vertical el suelo canonico inclinado se
   aproxima por el plano y=-1 (declarado). Obstaculo apoyado en
   el suelo que se mueve: el campo es el estacionario en su
   marco, sin capa limite de arrastre del suelo ni historia.
   Varios obstaculos con velocidades distintas: cada campo se
   transforma en su marco y se mezclan por SDF (aproximado,
   como la mezcla estatica). Angulos efectivos fuera de la
   envolvente entrenada extrapolan. Validado contra solver con
   mascara movil en docs/RESULTADOS.md 0.14. */
typedef struct {
    float cx, cy, cz, ax, ay, az, yaw, pitch, roll;
    float vx, vy, vz;
    int tipo;
} VolumenObstaculoEx;

/* Rejilla de voxeles nx*ny*nz (p. ej. 24,24,24 economico;
   32,32,32 calidad; 48,24,48 edificio). Pesos HX3D:
   weights/hexa_weights_3d.bin (fase 2) por defecto. */
Volumen* volumen_crear(const char* pesos_hexabrain3d,
                       int nx, int ny, int nz);
void     volumen_destruir(Volumen* v);
/* Sustituye la lista de obstaculos (maximo 16) y marca el campo
   para recalcular en el siguiente paso o consulta de rejilla. */
void     volumen_obstaculos(Volumen* v,
                            const VolumenObstaculo* obs, int n);
/* Como volumen_obstaculos pero con velocidad por obstaculo
   (Galileo 3D). volumen_obstaculos equivale a velocidad cero. */
void     volumen_obstaculos_ex(Volumen* v,
                               const VolumenObstaculoEx* obs, int n);
void     volumen_reynolds(Volumen* v, float re); /* recorta 30..300 */
/* Recalcula el campo en rejilla (banda estrecha: red solo cerca
   del obstaculo y en su estela, campo lejano analitico fuera).
   volumen_paso lo llama solo si la escena o Re cambiaron: el
   campo es estacionario y se amortiza entre fotogramas. */
void     volumen_actualizar_campo(Volumen* v);
int      volumen_voxeles_banda(const Volumen* v); /* evaluados con red */
void     volumen_emitir(Volumen* v, float x, float y, float z,
                        float radio, float cantidad);
void     volumen_emitir_por_segundo(Volumen* v, float x, float y,
                        float z, float radio,
                        float cantidad_por_segundo, float dt);
/* Un fotograma de transporte de humo, dt en segundos. */
void     volumen_paso(Volumen* v, float dt);
/* Consulta exacta de la red en un punto (sin banda estrecha):
   velocidad, presion relativa y SDF exacta al obstaculo mas
   cercano (sdf NULL si no interesa). Dentro del solido o bajo
   el suelo la velocidad es cero (proyeccion dura). Sin
   obstaculos devuelve el campo lejano (1,0,0). */
void     volumen_velocidad(Volumen* v, float x, float y, float z,
                           float* vx, float* vy, float* vz,
                           float* presion, float* sdf);
float    volumen_humo(Volumen* v, float x, float y, float z);
float    volumen_sdf(Volumen* v, float x, float y, float z);
/* Consulta por lotes (arrays de n; salidas NULL se omiten).
   Paralela con OpenMP si la libreria se compilo con el. */
void     volumen_campo_lote(Volumen* v, const float* xs,
                            const float* ys, const float* zs, int n,
                            float* vx, float* vy, float* vz,
                            float* presion, float* sdf);
void     volumen_humo_lote(Volumen* v, const float* xs,
                           const float* ys, const float* zs, int n,
                           float* humo);
/* Corte RGBA para depuracion/demo: eje 0 = plano z=posicion
   (x horizontal, y vertical), 1 = plano y=posicion (x,z),
   2 = plano x=posicion (z,y). Fila 0 arriba. Solido en gris. */
void     volumen_render_corte_rgba(Volumen* v, unsigned char* rgba,
                                   int ancho, int alto,
                                   int eje, float posicion);
/* Diagnostico: ruta SIMD elegida en tiempo de ejecucion
   ("AVX2+FMA", "SSE2" o "escalar") y diferencia maxima
   SIMD/escalar en n entradas pseudoaleatorias. */
const char* volumen_ruta_simd(const Volumen* v);
float    volumen_paridad_simd(Volumen* v, int n);
#ifdef __cplusplus
}
#endif
#endif
