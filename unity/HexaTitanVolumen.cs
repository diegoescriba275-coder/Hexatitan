// HexaTitan 0.14 para Unity: modo volumen 3D. Autor: Didac.
// Componente arrastrable: asigna edificios (caja), esferas y
// capsulas por su Transform (posicion, localScale y rotacion
// completa) y emisores; el humo se muestra como corte RGBA en
// una textura (viabilidad declarada: no hay textura 3D ni
// volumen rendering, el corte es para depuracion/demo y el
// campo se consulta con VelocidadEn/HumoEn para gameplay).
// Solo bloquean el humo los obstaculos asignados a este
// componente; los colliders no asignados no cuentan como solido.
// Obstaculos estaticos: reenviarlos cada fotograma no recalcula
// el campo (el motor detecta que no cambian). Obstaculos con
// Rigidbody: su velocidad pasa al motor (Galileo 3D, 0.14) y
// arrastran el fluido; moverlos recalcula el campo.
// Mapeo: el parche cubre tamParche^3 unidades de mundo centradas
// en centroParche; motor x = Unity x (flujo +x), y = altura,
// z motor = -z Unity (conserva la orientacion de la rotacion).
// Cero asignaciones por fotograma en Update. NO verificado en
// editor Unity real: simbolos comprobados contra libhexatitan.so
// con nm -D, falta probarlo en la escena de Didac.
using System;
using System.Runtime.InteropServices;
using UnityEngine;

public class HexaTitanVolumen : MonoBehaviour
{
    [DllImport("hexatitan")] static extern IntPtr volumen_crear(string pesos, int nx, int ny, int nz);
    [DllImport("hexatitan")] static extern void volumen_destruir(IntPtr v);
    [DllImport("hexatitan")] static extern void volumen_obstaculos_ex(IntPtr v, Obs[] obs, int n);
    [DllImport("hexatitan")] static extern void volumen_reynolds(IntPtr v, float re);
    [DllImport("hexatitan")] static extern void volumen_emitir_por_segundo(IntPtr v, float x, float y, float z, float radio, float cantidadPorSegundo, float dt);
    [DllImport("hexatitan")] static extern void volumen_paso(IntPtr v, float dt);
    [DllImport("hexatitan")] static extern void volumen_render_corte_rgba(IntPtr v, byte[] rgba, int ancho, int alto, int eje, float posicion);
    [DllImport("hexatitan")] static extern void volumen_velocidad(IntPtr v, float x, float y, float z, out float vx, out float vy, out float vz, out float presion, out float sdf);
    [DllImport("hexatitan")] static extern float volumen_humo(IntPtr v, float x, float y, float z);

    // Espejo de VolumenObstaculoEx en C (12 float + int, 52 B).
    [StructLayout(LayoutKind.Sequential)]
    struct Obs
    {
        public float cx, cy, cz, ax, ay, az, yaw, pitch, roll;
        public float vx, vy, vz; // Galileo 3D, unidades motor/s
        public int tipo; // 0 esfera, 1 caja, 2 capsula
    }

    public string rutaPesos = "hexa_weights_3d.bin";
    public int rejillaX = 48, rejillaY = 24, rejillaZ = 48;
    public float reynolds = 100f;
    public Transform[] edificios; // caja: semiejes = localScale/2
    public Transform[] esferas;   // radio = localScale.x/2
    public Transform[] capsulas;  // radio = localScale.x/2,
                                  // semialtura = localScale.y/2
    public Transform[] emisores;
    public float cantidadEmisorPorSegundo = 2f;
    public float radioEmisor = 0.18f; // unidades de mundo
    public Vector3 centroParche = Vector3.zero;
    public float tamParche = 2f;
    public int ejeCorte = 0;          // 0 plano z, 1 plano y, 2 plano x
    public float posicionCorte = 0f;  // en coordenadas del motor
    public Renderer destino;

    float Escala { get { return 2f / Mathf.Max(tamParche, 0.001f); } }
    Vector3 AMotor(Vector3 p)
    {
        float e = Escala;
        return new Vector3((p.x - centroParche.x) * e,
                           (p.y - centroParche.y) * e,
                           -(p.z - centroParche.z) * e);
    }
    // Descompone la rotacion del Transform a yaw/pitch/roll del
    // motor (R = Ry(yaw) Rz(pitch) Rx(roll)), con z motor = -z
    // Unity aplicado a la matriz (M R M, M = diag(1,1,-1)).
    void Angulos(Transform t, out float yaw, out float pitch,
                 out float roll)
    {
        Vector3 bx = t.TransformDirection(Vector3.right).normalized;
        Vector3 by = t.TransformDirection(Vector3.up).normalized;
        Vector3 bz = t.TransformDirection(Vector3.forward).normalized;
        // columnas bx,by,bz; filas x,y,z; signo M en fila/columna z
        float r00 = bx.x, r10 = bx.y, r20 = -bx.z;
        float r11 = by.y, r12 = -bz.y;
        pitch = Mathf.Asin(Mathf.Clamp(r10, -1f, 1f));
        if (Mathf.Abs(Mathf.Cos(pitch)) > 1e-4f)
        {
            yaw = Mathf.Atan2(-r20, r00);
            roll = Mathf.Atan2(-r12, r11);
        }
        else { yaw = 0f; roll = 0f; }
    }

    IntPtr motor; Texture2D textura; byte[] pixeles; Obs[] obsBuffer;
    Rigidbody[] cuerposEd, cuerposEs, cuerposCap;

    void Start()
    {
        motor = volumen_crear(rutaPesos, rejillaX, rejillaY, rejillaZ);
        if (motor == IntPtr.Zero)
        {
            Debug.LogError("HexaTitanVolumen: no se pudieron cargar los pesos " + rutaPesos);
            return;
        }
        volumen_reynolds(motor, reynolds);
        textura = new Texture2D(256, 128, TextureFormat.RGBA32, false);
        pixeles = new byte[256 * 128 * 4];
        int n = (edificios != null ? edificios.Length : 0)
              + (esferas != null ? esferas.Length : 0)
              + (capsulas != null ? capsulas.Length : 0);
        obsBuffer = new Obs[Mathf.Max(n, 1)];
        cuerposEd = Cuerpos(edificios);
        cuerposEs = Cuerpos(esferas);
        cuerposCap = Cuerpos(capsulas);
        if (destino != null) destino.material.mainTexture = textura;
    }

    static Rigidbody[] Cuerpos(Transform[] lista)
    {
        if (lista == null) return null;
        Rigidbody[] c = new Rigidbody[lista.Length];
        for (int i = 0; i < lista.Length; i++)
            c[i] = lista[i].GetComponent<Rigidbody>();
        return c;
    }

    int Rellenar(Transform[] lista, Rigidbody[] cuerpos, int tipo,
                 int nObs)
    {
        if (lista == null) return nObs;
        float e = Escala;
        for (int i = 0; i < lista.Length; i++, nObs++)
        {
            Transform t = lista[i];
#if UNITY_2023_3_OR_NEWER
            Vector3 vel = cuerpos[i] != null
                ? cuerpos[i].linearVelocity : Vector3.zero;
#else
            Vector3 vel = cuerpos[i] != null
                ? cuerpos[i].velocity : Vector3.zero;
#endif
            Vector3 pm = AMotor(t.position);
            float yaw, pitch, roll;
            Angulos(t, out yaw, out pitch, out roll);
            Vector3 s = t.localScale;
            Obs o = new Obs();
            o.cx = pm.x; o.cy = pm.y; o.cz = pm.z;
            // velocidad mundo/s -> motor/s (z motor = -z Unity)
            o.vx = vel.x * e; o.vy = vel.y * e; o.vz = -vel.z * e;
            o.yaw = yaw; o.pitch = pitch; o.roll = roll;
            o.tipo = tipo;
            if (tipo == 0)
            {
                o.ax = o.ay = o.az = Mathf.Abs(s.x) * 0.5f * e;
            }
            else if (tipo == 2)
            {
                o.ax = o.az = Mathf.Abs(s.x) * 0.5f * e;
                o.ay = Mathf.Abs(s.y) * 0.5f * e;
            }
            else
            {
                o.ax = Mathf.Abs(s.x) * 0.5f * e;
                o.ay = Mathf.Abs(s.y) * 0.5f * e;
                o.az = Mathf.Abs(s.z) * 0.5f * e;
            }
            obsBuffer[nObs] = o;
        }
        return nObs;
    }

    void Update()
    {
        if (motor == IntPtr.Zero) return;
        int nObs = 0;
        nObs = Rellenar(edificios, cuerposEd, 1, nObs);
        nObs = Rellenar(esferas, cuerposEs, 0, nObs);
        nObs = Rellenar(capsulas, cuerposCap, 2, nObs);
        // Siempre, tambien con nObs=0, para limpiar retirados.
        volumen_obstaculos_ex(motor, obsBuffer, nObs);
        if (emisores != null)
            for (int i = 0; i < emisores.Length; i++)
            {
                Vector3 em = AMotor(emisores[i].position);
                volumen_emitir_por_segundo(
                    motor, em.x, em.y, em.z, radioEmisor * Escala,
                    cantidadEmisorPorSegundo, Time.deltaTime);
            }
        volumen_paso(motor, Time.deltaTime);
        volumen_render_corte_rgba(motor, pixeles, 256, 128,
                                  ejeCorte, posicionCorte);
        textura.LoadRawTextureData(pixeles);
        textura.Apply();
    }

    // Consulta para gameplay (NPC, proyectiles, viento): posicion
    // en unidades de mundo, velocidad devuelta en ejes Unity.
    public Vector3 VelocidadEn(Vector3 posicionMundo)
    {
        if (motor == IntPtr.Zero) return Vector3.zero;
        Vector3 pm = AMotor(posicionMundo);
        float vx, vy, vz, presion, sdf;
        volumen_velocidad(motor, pm.x, pm.y, pm.z,
                          out vx, out vy, out vz, out presion, out sdf);
        return new Vector3(vx, vy, -vz);
    }
    public float HumoEn(Vector3 posicionMundo)
    {
        if (motor == IntPtr.Zero) return 0f;
        Vector3 pm = AMotor(posicionMundo);
        return volumen_humo(motor, pm.x, pm.y, pm.z);
    }

    void OnDestroy()
    {
        if (motor != IntPtr.Zero) volumen_destruir(motor);
        if (textura != null) Destroy(textura);
    }
}
