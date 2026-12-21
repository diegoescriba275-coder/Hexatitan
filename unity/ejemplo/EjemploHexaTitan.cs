// Ejemplo minimo HexaTitan volumen para Unity. Autor: Didac (2026-12-21).
// NO verificado en editor Unity real: simbolos C comprobados con
// nm -D, escena pendiente de probar en el PC de Didac.
// Uso: ver README_EJEMPLO.md de esta carpeta.
using UnityEngine;

public class EjemploHexaTitan : MonoBehaviour
{
    public HexaTitanVolumen volumen;   // componente en un Quad de corte
    public Transform dron;             // se deja llevar por el viento

    void Update()
    {
        if (volumen == null || dron == null) return;
        Vector3 viento = volumen.VelocidadEn(dron.position);
        float humo = volumen.HumoEn(dron.position);
        // Gameplay de ejemplo: arrastre suave + aviso si hay humo.
        dron.position += viento * (0.35f * Time.deltaTime);
        if (humo > 0.05f)
            Debug.Log("Dron dentro del penacho, humo=" + humo.ToString("F3"));
    }
}
