# Progreso del port de Shrek 2 (PS2, PAL, SLES_523.82)

## Estado (27/12/2026)
| Parte | Estado |
|---|---|
| Menús, historia inicial y primer nivel (Ciénaga) | Funcionan a 25 imágenes por segundo (una cada dos refrescos de 50), que es la velocidad original |
| Guardar y cargar partida | Funcionan |
| Mando | Funciona; probado con un GameSir Nova Lite por Bluetooth |
| Ajustes gráficos en Opciones, con foto en la página derecha | Funcionan en el menú principal y en la pausa |
| 16:9 real | Más escenario a los lados y marcador sin deformar |
| Niveles posteriores al primero | **Sin probar** |
| Vídeo de introducción (`INTRO.PSS`) | No se reproduce: lo lanza el cargador original, que el port se salta |

## Cómo se trabaja
- `scripts\run-game.ps1 -Seconds N -Name x -Keys "11=X" -ShotAt 14` hace una prueba automática. Usa su propia tarjeta de memoria y sus ajustes, ignora los mandos y su ventana se titula «PRUEBA AUTOMATICA». `-KeepCard` sigue con la tarjeta de la prueba anterior.
- `scripts\contact.ps1 x` junta las capturas en `tmp\x-sheet.png`.
- `Jugar.cmd` apunta en `tmp\jugar.txt` lo que llega del mando y lo que lee el juego (`PS2X_PAD_LOG=1`).
- `PS2X_HD_LOG=1` dice por qué la tarjeta gráfica no puede dibujar sola una imagen.
- `scripts\update-patches.ps1` guarda los cambios de PS2Recomp en `patches\` y comprueba que recrean los mismos archivos. Lo propio de Shrek 2 está en `0010-shrek2.patch`.
- Las pruebas automáticas se turnan con las del port de MotoGP 3 mediante el mutex `Local\recomp-prueba`: esperan hasta 90 s.

## Hallazgos
- `SHREK2.ELF` trae todos los símbolos; `scripts\asm.ps1` los usa.
- **Memoria:** la reserva del runtime y la del juego se solapaban si el inicio no era múltiplo de 16. El síntoma era una pantalla negra al arrancar.
- **Tarjeta de memoria:** para saber si hay partida, el juego llama a `sceMcGetDir` con un máximo de −1, que pide solo la cuenta. La base devolvía 0.
- **Pausa:** el fondo es una copia de la pantalla que el juego hace dentro de la memoria de vídeo. Si la tarjeta dibuja sola y hay que volver al procesador, a la memoria le falta esa copia. Antes salía ruido de colores detrás del libro (al entrar en «Elige jugadores» o al cambiar «Detalle 3D», y ya no se iba hasta salir de la pausa). Ahora la tarjeta devuelve lo que solo tenía ella (`askBack` y `bringBack` en `gs_hd_recorder.cpp`). Tras cambiar «Detalle 3D» en pausa, la foto del fondo queda a la resolución original hasta que se vuelve a pausar. Además, para que el cambio ocurra menos:
  - Pintar una página entera por franjas cuenta como borrarla, aunque lleve transparencia, si el papel es opaco y está en primer plano.
  - Una textura puede compartir memoria con una página que todavía se está pintando, hasta que acaba la imagen.
- **16:9:** el ancho de la cámara está en `0x379948` (1,0 normal; 0,75 ancho). El marcador tiene el suyo en `0x360AB4`, y su letra en `+0x10` de la fuente a la que apunta `0x367A18`.
- **FPS:** Gráficos ofrece Original, 30 y 60. En los ajustes, `fps=` admite además 120, 140 y -1 (ilimitado), solo a mano. La velocidad del juego no cambia: `endScene`, en `game_override_shrek2.cpp`, ajusta el paso de tiempo (`0x387280`).
- **Golpe de Asno:** `ShockWaveFX` copia la pantalla a otra textura a mitad del dibujo y la pinta deformada. El motor tomaba esa copia por la imagen final; si la televisión pedía imagen en ese momento, el dibujo volvía al procesador, a la resolución original y a menos de la mitad de velocidad. Ahora `TrackFullFrame` no cambia de imagen por una copia que no va a una zona que la televisión muestre. Lo vigila la prueba «a copy of the screen made halfway through a picture…».
- **Dibujos planos superpuestos:** la GS corta la profundidad a enteros y la tarjeta la compara con decimales, y un cartel sobre un fondo podía salir cortado. Los triángulos con un paso de profundidad o menos entre vértices llevan ahora una sola. Arreglo traído del port de MotoGP 3; en Shrek 2 no se había visto el fallo.
- **Personajes:** R1 y L1 cambian entre Shrek, Fiona, Asno y Galletita; triángulo usa el poder. El bastón se lanza con salto y cuadrado.
- **Fotos de los ajustes:** se leen de `MENU.PAK`, de la copia del jugador. En el repositorio no hay ninguna imagen.

## Pruebas
- `ps2x_tests`: 590 de 590. IOP: 5 de 5 programas.
- `gs_cache`: 43 de 45. Las dos que fallan (`alias_lanes`, `physical_tag_aliases`) ya fallaban antes de estos cambios.

## Pendiente
- **Parar el tiempo con Fiona:** usa el mismo efecto que el golpe de Asno, pero no se ha probado con el arreglo. Lo probará el jugador cuando la historia le dé ese poder.
- **Zumbido del bastón de Galletita:** el jugador notó que a veces no sonaba y después dijo que ya va bien. No se cambió nada del sonido ni se encontró la causa; en las pruebas sonó en todos los lanzamientos. Si vuelve: el juego solo lo pide al lanzar (`0x1C3340`) y no lo repite hasta que el bastón vuelve a la mano (`0x1C3D38`).
- **60 FPS** no siempre llega a 60 en el nivel: en las últimas pruebas, 59 a 60 en 4:3 y unas 57 en 16:9 real. Lo limita el hilo del juego.
- Con detalle 8 hubo tramos lentos en la escena inicial (26 a 46 refrescos por segundo, de 50) en una prueba. Sin investigar.
- Jugar los demás niveles y la historia sin saltar escenas.
- Al cambiar la forma de pantalla con el libro abierto, el libro no toma la proporción nueva hasta que se cierra y se vuelve a abrir.
- En el menú principal, el dibujo vuelve un momento al procesador al pasar algunas páginas. No se aprecia en pantalla. Pasó también una vez a 60 FPS y 16:9 al salir del cuento inicial, durante medio segundo (`a clear stopped halfway, page 460`).
