# Progreso del port de Shrek 2 (PS2, PAL, SLES_523.82)

## Estado (27/12/2026)
| Parte | Estado |
|---|---|
| Menús, historia inicial y primer nivel (Ciénaga) | Funcionan a 50 imágenes por segundo, que es la velocidad original |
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

## Hallazgos
- `SHREK2.ELF` trae todos los símbolos; `scripts\asm.ps1` los usa.
- **Memoria:** la reserva del runtime y la del juego se solapaban si el inicio no era múltiplo de 16. El síntoma era una pantalla negra al arrancar.
- **Tarjeta de memoria:** para saber si hay partida, el juego llama a `sceMcGetDir` con un máximo de −1, que pide solo la cuenta. La base devolvía 0.
- **Pausa:** el fondo es una copia de la pantalla que el juego hace dentro de la memoria de vídeo. Si la tarjeta dibuja sola y hay que volver al procesador, esa copia se pierde y sale ruido. Se evita así:
  - Pintar una página entera por franjas cuenta como borrarla, aunque lleve transparencia, si el papel es opaco y está en primer plano.
  - Una textura puede compartir memoria con una página que todavía se está pintando, hasta que acaba la imagen.
- **16:9:** el ancho de la cámara está en `0x379948` (1,0 normal; 0,75 ancho). El marcador tiene el suyo en `0x360AB4`, y su letra en `+0x10` de la fuente a la que apunta `0x367A18`.
- **Fotos de los ajustes:** se leen de `MENU.PAK`, de la copia del jugador. En el repositorio no hay ninguna imagen.

## Pruebas
- `ps2x_tests`: 586 de 586. IOP: 5 de 5 programas.
- `gs_cache`: 43 de 45. Las dos que fallan (`alias_lanes`, `physical_tag_aliases`) ya fallaban antes de estos cambios.

## Pendiente
- Jugar los demás niveles y la historia sin saltar escenas.
- Al cambiar la forma de pantalla con el libro abierto, el libro no toma la proporción nueva hasta que se cierra y se vuelve a abrir.
- En el menú principal, el dibujo vuelve un momento al procesador al pasar algunas páginas. No se aprecia en pantalla.
