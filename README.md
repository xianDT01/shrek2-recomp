# Shrek 2 (PS2, PAL) en PC por recompilación estática

El ejecutable del juego se traduce a C++ con [PS2Recomp](https://github.com/ran-j/PS2Recomp) y se compila para Windows.
Hace falta tu propia copia del juego (SLES_523.82). **Aquí no hay nada del juego**: ni la ISO, ni sus archivos, ni el C++ generado.

La base (runtime, parches y scripts) viene del port de MotoGP 3. El estado y los hallazgos están en [PROGRESO.md](PROGRESO.md).

## Pasos
1. Extraer la ISO en `game\`.
2. `scripts\build-ps2recomp.ps1`: aplica los parches y compila las herramientas y las pruebas.
3. `scripts\recompile.ps1`: genera el C++ en `generated\`.
4. `scripts\recompile-vu1.ps1`: traduce los microprogramas de la VU1.
5. `scripts\build-game.ps1`: compila el juego.
6. `Jugar.cmd`: abre el juego (`scripts\run-game.ps1` sirve para las pruebas).

## Licencia
GPLv3, la misma que PS2Recomp, porque los parches modifican su código. Ver [LICENSE](LICENSE).
