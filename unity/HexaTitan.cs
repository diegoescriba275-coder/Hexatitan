// HexaTitan para Unity: componente arrastrable.
// Coloca este script en un GameObject con un Quad o RawImage, asigna
// los obstaculos (transforms + radio en unidades de mundo) y emisores.
using System;
using System.Runtime.InteropServices;
using UnityEngine;

public class HexaTitan : MonoBehaviour
{
    [DllImport("hexatitan")] static extern IntPtr fluido_crear(string pesos, int rejilla);
    [DllImport("hexatitan")] static extern void fluido_destruir(IntPtr f);
    [DllImport("hexatitan")] static extern void fluido_obstaculos_vel(IntPtr f, float[] obs, int n);
    [DllImport("hexatitan")] static extern void fluido_obstaculos_ex(IntPtr f, ObsEx[] obs, int n);

    // Espejo de FluidoObstaculoEx en C (7 float + int, 32 bytes).
    [StructLayout(LayoutKind.Sequential)]
    struct ObsEx
    {
        public float cx, cy, ax, ay, angulo, vx, vy;
        public int tipo; // 0 circulo, 1 rectangulo
    }
    [DllImport("hexatitan")] static extern void fluido_reynolds(IntPtr f, float re);
    [DllImport("hexatitan")] static extern void fluido_emitir_por_segundo(IntPtr f, float x, float y, float radio, float cantidadPorSegundo, float dt);
    [DllImport("hexatitan")] static extern void fluido_paso(IntPtr f, float dt);
    [DllImport("hexatitan")] static extern void fluido_render_sombreado(IntPtr f, byte[] rgba, int ancho, int alto);

    public string rutaPesos = "hexa_weights_7d.bin";
    public int rejilla = 64;
    public float reynolds = 100f;
    public Transform[] obstaculos;
    public float radioObstaculo = 0.25f;
    // Edificios rectangulares (0.10): semianchos = localScale/2,
    // angulo = rotacion Z. Plataforma principal: PC.
    public Transform[] edificios;
    public Vector2 emisor = new Vector2(-0.85f, 0f); // en unidades de mundo
    public float cantidadEmisorPorSegundo = 36f; // 0,6 por fotograma a 60 fps
    public float radioEmisor = 0.12f;            // en unidades de mundo
    // Mapeo mundo -> dominio del motor [-1,1]^2 (0.12): el parche cubre
    // tamParche x tamParche unidades de mundo centradas en centroParche.
    // Con los valores por defecto (centro 0, tam 2) es la identidad,
    // como el comportamiento anterior.
    public Vector2 centroParche = Vector2.zero;
    public float tamParche = 2f;
    public Renderer destino;

    float Escala { get { return 2f / Mathf.Max(tamParche, 0.001f); } }
    Vector2 AMotor(Vector3 p)
    {
        float e = Escala;
        return new Vector2((p.x - centroParche.x) * e, (p.y - centroParche.y) * e);
    }

    IntPtr motor; Texture2D textura; byte[] pixeles; ObsEx[] obsBuffer; Rigidbody[] cuerpos; Rigidbody[] cuerposEd;

    void Start()
    {
        motor = fluido_crear(rutaPesos, rejilla);
        if (motor == IntPtr.Zero) { Debug.LogError("HexaTitan: no se pudieron cargar los pesos " + rutaPesos); return; }
        fluido_reynolds(motor, reynolds);
        textura = new Texture2D(256, 256, TextureFormat.RGBA32, false);
        pixeles = new byte[256 * 256 * 4];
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
        if (motor == IntPtr.Zero) return;
        int nObs = 0;
        if (obstaculos != null)
            for (int i = 0; i < obstaculos.Length; i++, nObs++)
            {
#if UNITY_2023_3_OR_NEWER
                Vector3 v = cuerpos[i] != null ? cuerpos[i].linearVelocity : Vector3.zero;
#else
                Vector3 v = cuerpos[i] != null ? cuerpos[i].velocity : Vector3.zero;
#endif
                Vector2 pm = AMotor(obstaculos[i].position);
                float e = Escala;
                obsBuffer[nObs] = new ObsEx {
                    cx = pm.x, cy = pm.y,
                    ax = radioObstaculo * e, ay = radioObstaculo * e, angulo = 0f,
                    vx = v.x * e, vy = v.y * e, tipo = 0 };
            }
        if (edificios != null)
            for (int i = 0; i < edificios.Length; i++, nObs++)
            {
#if UNITY_2023_3_OR_NEWER
                Vector3 v = cuerposEd[i] != null ? cuerposEd[i].linearVelocity : Vector3.zero;
#else
                Vector3 v = cuerposEd[i] != null ? cuerposEd[i].velocity : Vector3.zero;
#endif
                Vector2 pm = AMotor(edificios[i].position);
                float e = Escala;
                obsBuffer[nObs] = new ObsEx {
                    cx = pm.x, cy = pm.y,
                    ax = edificios[i].localScale.x * 0.5f * e,
                    ay = edificios[i].localScale.y * 0.5f * e,
                    angulo = edificios[i].eulerAngles.z * Mathf.Deg2Rad,
                    vx = v.x * e, vy = v.y * e, tipo = 1 };
            }
        // Siempre, tambien con nObs=0, para limpiar obstaculos retirados.
        fluido_obstaculos_ex(motor, obsBuffer, nObs);
        Vector2 em = AMotor(emisor);
        fluido_emitir_por_segundo(motor, em.x, em.y, radioEmisor * Escala,
                                  cantidadEmisorPorSegundo, Time.deltaTime);
        fluido_paso(motor, Time.deltaTime);
        fluido_render_sombreado(motor, pixeles, 256, 256);
        textura.LoadRawTextureData(pixeles);
        textura.Apply();
    }

    void OnDestroy()
    {
        if (motor != IntPtr.Zero) fluido_destruir(motor);
        if (textura != null) Destroy(textura);
    }
}
