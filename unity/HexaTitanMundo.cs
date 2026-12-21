// HexaTitan mundo abierto para Unity: componente arrastrable.
// Mapa de parches locales; solo se simulan los cercanos al jugador,
// con presupuesto de parches por fotograma. Cero asignaciones por
// fotograma: buffers y Rigidbody se crean una vez en Start.
using System;
using System.Runtime.InteropServices;
using UnityEngine;

public class HexaTitanMundo : MonoBehaviour
{
    [DllImport("hexatitan")] static extern IntPtr mundo_crear(string pesos, int parchesX, int parchesY, float tamParche);
    [DllImport("hexatitan")] static extern void mundo_destruir(IntPtr m);
    [DllImport("hexatitan")] static extern void mundo_obstaculos_vel(IntPtr m, float[] obs, int n);
    [DllImport("hexatitan")] static extern void mundo_obstaculos_ex(IntPtr m, ObsEx[] obs, int n);

    [StructLayout(LayoutKind.Sequential)]
    struct ObsEx
    {
        public float cx, cy, ax, ay, angulo, vx, vy;
        public int tipo; // 0 circulo, 1 rectangulo (edificio)
    }
    [DllImport("hexatitan")] static extern void mundo_emitir_por_segundo(IntPtr m, float x, float y, float radio, float cantidadPorSegundo, float dt);
    [DllImport("hexatitan")] static extern void mundo_paso(IntPtr m, float dt, float jugadorX, float jugadorY, float radioActivo);
    [DllImport("hexatitan")] static extern void mundo_presupuesto(IntPtr m, int maxParches);
    [DllImport("hexatitan")] static extern int mundo_parches_activos(IntPtr m);
    [DllImport("hexatitan")] static extern int mundo_parches_en_radio(IntPtr m);
    [DllImport("hexatitan")] static extern float mundo_humo(IntPtr m, float x, float y);
    [DllImport("hexatitan")] static extern void mundo_render_rgba(IntPtr m, byte[] rgba, int ancho, int alto);

    public string rutaPesos = "hexa_weights_7d.bin";
    public int parchesX = 8;
    public int parchesY = 8;
    public float tamParche = 2f;          // unidades de mundo por parche
    public float radioActivo = 4.5f;      // distancia de simulacion
    public int presupuesto = 8;           // parches simulados por fotograma
    public Transform jugador;
    public Transform[] obstaculos;
    public float radioObstaculo = 0.4f;
    // Edificios rectangulares en coordenadas de mundo (0.10):
    // semianchos = localScale/2, angulo = rotacion Z.
    public Transform[] edificios;
    public Transform[] emisores;
    public float radioEmisor = 0.4f;
    public float cantidadEmisorPorSegundo = 120f; // 2 por fotograma a 60 fps
    public Renderer destino;
    public int resolucion = 512;

    IntPtr mundo; Texture2D textura; byte[] pixeles;
    ObsEx[] obsBuffer; Rigidbody[] cuerpos; Rigidbody[] cuerposEd;

    // Diagnostico para el HUD o el profiler de Unity.
    public int ParchesSimulados { get; private set; }
    public int ParchesEnRadio { get; private set; }

    void Start()
    {
        mundo = mundo_crear(rutaPesos, parchesX, parchesY, tamParche);
        if (mundo == IntPtr.Zero) { Debug.LogError("HexaTitanMundo: parametros invalidos"); return; }
        mundo_presupuesto(mundo, presupuesto);
        textura = new Texture2D(resolucion, resolucion, TextureFormat.RGBA32, false);
        pixeles = new byte[resolucion * resolucion * 4];
        int n = obstaculos != null ? obstaculos.Length : 0;
        int ne = edificios != null ? edificios.Length : 0;
        obsBuffer = new ObsEx[n + ne];
        cuerpos = new Rigidbody[n];
        cuerposEd = new Rigidbody[ne];
        for (int i = 0; i < n; i++) cuerpos[i] = obstaculos[i].GetComponent<Rigidbody>();
        for (int i = 0; i < ne; i++) cuerposEd[i] = edificios[i].GetComponent<Rigidbody>();
        if (destino != null) destino.material.mainTexture = textura;
    }

    void Update()
    {
        if (mundo == IntPtr.Zero) return;
        int nObs = 0;
        if (obstaculos != null)
            for (int i = 0; i < obstaculos.Length; i++, nObs++)
            {
#if UNITY_2023_3_OR_NEWER
                Vector3 v = cuerpos[i] != null ? cuerpos[i].linearVelocity : Vector3.zero;
#else
                Vector3 v = cuerpos[i] != null ? cuerpos[i].velocity : Vector3.zero;
#endif
                obsBuffer[nObs] = new ObsEx {
                    cx = obstaculos[i].position.x, cy = obstaculos[i].position.y,
                    ax = radioObstaculo, ay = radioObstaculo, angulo = 0f,
                    vx = v.x, vy = v.y, tipo = 0 };
            }
        if (edificios != null)
            for (int i = 0; i < edificios.Length; i++, nObs++)
            {
#if UNITY_2023_3_OR_NEWER
                Vector3 v = cuerposEd[i] != null ? cuerposEd[i].linearVelocity : Vector3.zero;
#else
                Vector3 v = cuerposEd[i] != null ? cuerposEd[i].velocity : Vector3.zero;
#endif
                obsBuffer[nObs] = new ObsEx {
                    cx = edificios[i].position.x, cy = edificios[i].position.y,
                    ax = edificios[i].localScale.x * 0.5f,
                    ay = edificios[i].localScale.y * 0.5f,
                    angulo = edificios[i].eulerAngles.z * Mathf.Deg2Rad,
                    vx = v.x, vy = v.y, tipo = 1 };
            }
        // Siempre, tambien con nObs=0, para limpiar obstaculos retirados.
        mundo_obstaculos_ex(mundo, obsBuffer, nObs);
        if (emisores != null)
            for (int i = 0; i < emisores.Length; i++)
                if (emisores[i] != null)
                    mundo_emitir_por_segundo(mundo, emisores[i].position.x,
                        emisores[i].position.y, radioEmisor,
                        cantidadEmisorPorSegundo, Time.deltaTime);
        Vector3 jp = jugador != null ? jugador.position : Vector3.zero;
        mundo_paso(mundo, Time.deltaTime, jp.x, jp.y, radioActivo);
        ParchesSimulados = mundo_parches_activos(mundo);
        ParchesEnRadio = mundo_parches_en_radio(mundo);
        mundo_render_rgba(mundo, pixeles, resolucion, resolucion);
        textura.LoadRawTextureData(pixeles);
        textura.Apply();
    }

    // Consulta de humo en coordenadas de mundo, para gameplay.
    public float HumoEn(Vector2 posicion)
    {
        return mundo == IntPtr.Zero ? 0f : mundo_humo(mundo, posicion.x, posicion.y);
    }

    void OnDestroy()
    {
        if (mundo != IntPtr.Zero) mundo_destruir(mundo);
        if (textura != null) Destroy(textura);
    }
}
