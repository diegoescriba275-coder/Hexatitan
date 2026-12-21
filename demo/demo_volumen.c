/* Demo HexaTitan 0.13 modo volumen: edificio + capsula inclinada
   en suelo, emisor aguas arriba, cortes RGBA a demo_volumen.ppm
   (arriba corte z=-0,28, abajo corte y=-0,55). Autor: Didac. */
#include "../include/volumen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
static double ahora(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + 1e-9 * ts.tv_nsec;
}
int main(void) {
    Volumen* v = volumen_crear("weights/hexa_weights_3d.bin",
                               48, 24, 48);
    if (!v) { fprintf(stderr, "sin pesos 3D\n"); return 1; }
    printf("ruta SIMD: %s, paridad max %.3g\n", volumen_ruta_simd(v),
           volumen_paridad_simd(v, 20000));
    VolumenObstaculo obs[2] = {
        {-0.20f,-0.55f,-0.28f, 0.22f,0.45f,0.25f, 0.25f,0,0, 1},
        { 0.25f,-0.58f, 0.30f, 0.16f,0.42f,0.16f, -0.3f,0.25f,0.2f, 2}
    };
    volumen_obstaculos(v, obs, 2);
    volumen_reynolds(v, 100.0f);
    double t0 = ahora();
    volumen_actualizar_campo(v);
    printf("campo 48x24x48 banda %d/%d vox en %.2f ms\n",
           volumen_voxeles_banda(v), 48 * 24 * 48,
           (ahora() - t0) * 1e3);
    float vx, vy, vz, p, sdf;
    volumen_velocidad(v, -0.20f, 0.05f, -0.28f, &vx, &vy, &vz, &p, &sdf);
    printf("sobre el tejado vx=%.3f vy=%.3f vz=%.3f p=%.3f\n",
           vx, vy, vz, p);
    volumen_velocidad(v, 0.35f, -0.55f, -0.28f, &vx, &vy, &vz, &p, &sdf);
    printf("estela edificio vx=%.3f vy=%.3f vz=%.3f\n", vx, vy, vz);
    t0 = ahora();
    for (int paso = 0; paso < 360; paso++) {
        volumen_emitir_por_segundo(v, -0.85f, -0.35f, -0.28f,
                                   0.18f, 2.0f, 1.0f / 60.0f);
        volumen_paso(v, 1.0f / 60.0f);
    }
    printf("transporte 360 pasos en %.1f ms (%.2f ms/paso)\n",
           (ahora() - t0) * 1e3, (ahora() - t0) * 1e3 / 360);
    double masa = 0, cxm = 0, cym = 0; float mx = 0; int dentro = 0;
    for (int iz = 0; iz < 48; iz++)
    for (int iy = 0; iy < 24; iy++)
    for (int ix = 0; ix < 48; ix++) {
        float x = -1 + 2.0f * (ix + 0.5f) / 48;
        float y = -1 + 2.0f * (iy + 0.5f) / 24;
        float z = -1 + 2.0f * (iz + 0.5f) / 48;
        float h = volumen_humo(v, x, y, z);
        masa += h; cxm += h * x; cym += h * y;
        if (h > mx) mx = h;
        if (volumen_sdf(v, x, y, z) < 0 && h > 0.01f) dentro++;
    }
    printf("humo masa %.3f centroide (%.3f, %.3f) max %.3f "
           "voxeles con humo dentro del solido %d\n",
           masa, masa ? cxm / masa : 0, masa ? cym / masa : 0,
           mx, dentro);
    int W = 384, H = 192;
    unsigned char* rgba = malloc((size_t)W * H * 4);
    FILE* f = fopen("demo_volumen.ppm", "wb");
    fprintf(f, "P6\n%d %d\n255\n", W, H * 2);
    for (int mitad = 0; mitad < 2; mitad++) {
        if (mitad == 0)
            volumen_render_corte_rgba(v, rgba, W, H, 0, -0.28f);
        else
            volumen_render_corte_rgba(v, rgba, W, H, 1, -0.55f);
        for (int i = 0; i < W * H; i++)
            fwrite(rgba + (size_t)i * 4, 1, 3, f);
    }
    fclose(f); free(rgba);
    printf("demo_volumen.ppm escrito\n");
    volumen_destruir(v);
    return 0;
}
