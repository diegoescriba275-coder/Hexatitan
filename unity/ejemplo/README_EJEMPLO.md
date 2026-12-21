# Escena Unity de ejemplo — instrucciones

Autor: Didac (2026-12-21). **No verificado en editor Unity
real.** Los símbolos que importan los `.cs` existen en
`libhexatitan.so` (comprobado con `nm -D`, 64 símbolos), pero la
escena hay que probarla en el PC de Didac.

1. Compila la librería para tu plataforma (`make lib` en Linux;
   en Windows haría falta compilar la DLL, sin probar).
2. En Unity: `Assets/Plugins/` ← librería nativa;
   `Assets/HexaTitan/` ← `HexaTitan.cs`, `HexaTitanMundo.cs`,
   `HexaTitanVolumen.cs` y `EjemploHexaTitan.cs`.
3. Copia `weights/hexa_weights_3d.bin` junto al ejecutable o
   ajusta `rutaPesos` en el inspector.
4. Escena: un Quad con `HexaTitanVolumen` (destino = su
   Renderer), un cubo en `edificios` (semiejes = localScale/2),
   una esfera en `esferas`, un objeto vacío en `emisores`
   delante del edificio, y un dron con `EjemploHexaTitan`
   apuntando al volumen.
5. Play: el corte RGBA debería mostrar el penacho subiendo
   sobre el tejado y el dron dejándose llevar por `VelocidadEn`.

Qué cuenta como sólido: solo los obstáculos asignados al
componente; colliders no asignados no bloquean el humo.
