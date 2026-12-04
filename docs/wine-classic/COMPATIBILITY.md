# Matriz de compatibilidad

## Comparación con Full del 29 de noviembre de 2026

En QEMU TCG Pentium III a 256 MiB, Full, Classic PIC y Core PIC
publicaron la primera ventana de Notepad en arranques fríos. La
repetición con la caché adaptable, el staging nuevo y el mismo fixture
pasó en los tres perfiles. Full registró un fallo de RpcSs durante el
arranque. Sigue abierta la intermitencia de creación de ventanas de
las series anteriores.

El mismo ejecutable de prueba instaló y desinstaló un MSI Intel de
versión mínima 1.0 en los tres perfiles, con el kernel de caché
adaptable. Comprobó el estado del producto y el valor real en
`HKCU\Software\BlesKernOS\ClassicMsiProbe`. El valor apareció al
instalar, desapareció al desinstalar y los tres procesos salieron con
código 0. El alcance es MSI con una acción de registro. Los asistentes
con interfaz, instaladores anteriores a MSI y medios comerciales
tienen pruebas independientes pendientes.

El paquete de prueba se genera en Windows con
`py -3.11 ports/wine/tests/classic-msi-package.py CLASSIC.MSI`. Compilar
`ports/wine/tests/classic-msi.c` para i386 con MinGW y enlazar
`-lmsi -ladvapi32`. Preparar con `classic-stage-baseline.py` usando
`--guest-exe` y `--guest-msi`, y exigir en el serial el marcador
`[CLASSIC:MSI] PASS install, registry and uninstall` y salida 0.

En los tres perfiles, el mismo PE creó una ventana ANSI con USER32,
inicializó DirectInput 5 y adquirió teclado y ratón en primer plano.
Obtuvo el estado de ambos dispositivos y salió con código 0.
`ports/wine/tests/classic-directinput.c` se compila para i386 con
`-ldinput -ldxguid -luser32`. La prueba lee el estado actual. Quedan
pendientes eventos durante una partida y mandos físicos.

El ejecutable NE de 16 bits también pasó en los tres perfiles. WineVDM
lo cargó, y un monitor nativo leyó el INI creado por el ejecutable
después de comprobar lectura, ventana y `TextOut`.
`ports/wine/tests/classic-win16.c` se compila con Open Watcom para
Windows de 16 bits. Se instala como `--guest-exe` y se usa
`classic-win16-monitor.c` como fixture nativo. La aceptación comprueba
el marcador `[CLASSIC:NE] PASS INI, USER and GDI` además de la salida 0
del launcher.
[Comparación, hashes y marcadores](evidence/priority-memory-2026-11-29/summary.json).

## Resultados anteriores

2026-11-28. Los resultados históricos no son una regresión actual aprobada.
«No probado» significa que no se completó una prueba de funcionalidad de la
aplicación real con este conjunto de binarios. Primera superficie tampoco
demuestra respuesta, edición, guardado, sonido ni estabilidad.

| Aplicación | Original, evidencia anterior | Revalidación actual / perfiles reducidos |
|---|---|---|
| Wine Notepad | Teclado/portapapeles/Vision en evidencia 2026-10-15 | En Original, Classic v1 y Core v1 se verificaron teclado y portapapeles antes y después de reiniciar Vision, TCG 256 MiB. Core v2 pasó un ciclo a 248 MiB y el candidato compacto pasó dos a 200 MiB sin swap. A 192 MiB el resultado es variable. Guardado y sesiones largas pendientes. [248 MiB](evidence/core-media-v2-248-focus/result.json) [200 MiB](evidence/core-compact-pool-200-vfs-bypass/result.json) [192 MiB](evidence/core-compact-pool-192-heap48-observe/result.json) |
| WinZip 8 | ZIP y extracción documentados en WINE_MEMORY_OPTIMIZATION.md | No probado |
| Word 97 / Office 97 | Asistente parcial documentado, no suite instalada funcional | No probado |
| Office 2000 | No establecido | No probado |
| Photoshop 4 | No establecido | No probado |
| Quake II | Partida y ruta óptica documentadas; no certificación física | No probado |
| Half-Life 1.1.0.8 | Instalación existente, Core PIC, WHPX Pentium III, 256 MiB, VMware SVGA | El control falló al inicializar WineD3D. Con la detección temprana de FBO se abre el menú y se llega a Black Mesa al iniciar partida en modo software y en ventana. [Ensayo](evidence/halflife-whpx-2026-11-29/result.json) |
| StarCraft | No establecido en esta auditoría | No probado |
| Age of Empires II | No establecido en esta auditoría | No probado |
| FIFA 2000 | Evidencias anteriores de texturas/rendimiento; pendientes sesiones largas | No probado |
| DirectDraw Lock/Blt/Lock | Probes anteriores con VirGL en games32-2026-10-15 | El renderer predeterminado produjo una lectura nula y salida 5 en `DirectDrawCreateEx` en Full y Core PIC con VGA std. Con GDI y el mismo PE, Full, Classic y Core PIC verificaron 65.536 píxeles y salieron con 0. Classic pasó al repetir con la misma imagen tras un fallo al crear la ventana. [Full](evidence/classic-directdraw-r2/full-gdi-proof/result.json) [Classic](evidence/classic-directdraw-r2/classic-gdi-retry/result.json) [Core PIC](evidence/classic-directdraw-r2/core-pic-gdi/result.json) |
| D3D/OpenGL sintéticos | Probes en ports/wine/tests y evidencia games32-2026-10-15 | No reejecutados como pruebas de render en esta ronda |
| OLE y shell links Win32 | Full, Core y Classic | Los tres perfiles guardaron y recargaron un `.lnk` desde `IShellLinkA` e `IPersistFile`. Se comprobaron ruta, argumentos y salida 0. [Full](evidence/classic-link-full-r1/result.json) [Core](evidence/classic-link-core-r1/result.json) [Classic](evidence/classic-link-classic-r1/result.json) |
| Core experimental con PIC | QEMU TCG, 192 y 256 MiB | Dos ciclos de Notepad pasaron a 192 MiB, con teclado, portapapeles y cierre. A 256 MiB pasaron Notepad, persistencia de `.lnk` con OLE y PCM WinMM. AC97 confirmó 205 ciclos del tono en tramos interrumpidos. [192 MiB](evidence/resume-2026-11-29/192-pic-compact-monitor-r1/result.json) [OLE](evidence/memory-audit-pic-r2/link/result.json) [WinMM](evidence/memory-audit-pic-r2/winmm/wave.json) |
| Classic experimental con PIC | QEMU TCG Pentium III, 256 MiB | Dos ciclos de Notepad con cierre y mediciones de memoria. La batería previa verificó DirectDraw con GDI por aplicación, OLE y DirectSound con AC97 en el reintento. [Notepad](evidence/resume-2026-11-29/256-classic-pic-audit-r1/result.json) |
| WineMine incluido en Wine | Core PIC a 160 MiB, Classic PIC a 256 MiB | Tablero pintado, casilla revelada mediante clic y píxeles iniciales restaurados con F2. [Core](evidence/resume-2026-11-29/winemine-game-core-r2/result.json) [Classic](evidence/resume-2026-11-29/winemine-game-classic-r2/result.json) |
| WinMM, pausa y reanudación | Core PIC a 160 MiB, Classic PIC a 256 MiB | El cursor de PCM mono 8 bits a 11.025 Hz se mantuvo durante 250 ms de pausa. Reanudación, `WHDR_DONE`, liberación del dispositivo y salida 0 pasaron. AC97 capturó 829 y 815 ciclos identificables de 441 Hz, respectivamente. [Core](evidence/resume-2026-11-29/winmm-pause-core/wave.json) [Classic](evidence/resume-2026-11-29/winmm-pause-classic/wave.json) |
| Notepad Classic compilado | ATA, prefijo existente, QEMU TCG 256 MiB | Dos ciclos de apertura, teclado, portapapeles, descarte y cierre con código 0 en el mismo invitado. [Classic](evidence/internal-built-classic-existing-r1/result.json) |
| Notepad Classic compilado, prefijo nuevo | ATA, unidad C: vacía, QEMU TCG 512 MiB | `wineboot` creó el prefijo. La repetición con 600 s confirmó teclado, portapapeles, cierre 0 y la última muestra de RAM. [Resultado](evidence/internal-built-classic-fresh-r2/result.json) |
| Notepad Core compilado a 200 MiB | ATA, prefijo existente, QEMU TCG | La primera prueba falló en la reapertura. La repetición con traza de procesos pasó dos ciclos, sin swap ni fallos de asignación registrados. [Primer ensayo](evidence/internal-built-core-200-ata-r1) [Repetición](evidence/internal-built-core-200-ata-r2/result.json) |
| Notepad Core compilado por USB | UHCI, prefijo existente, QEMU TCG 256 MiB | Falló la primera prueba antes de crear ventana. La repetición con traza habilitada pasó el ciclo completo. [Primer ensayo](evidence/internal-built-core-usb-gui-r1/failure.json) [Repetición](evidence/internal-built-core-usb-gui-r2/result.json) |
| WinMM PCM | Full, Core y Classic compilados, QEMU TCG 256 MiB | El mismo PE abrió waveOut por OSS, recibió `WHDR_DONE` y salió con código 0. La captura AC97 confirmó 203 ciclos del tono de 441 Hz, con interrupciones en los tres perfiles. [Full](evidence/classic-winmm-full-r1/result.json) [Core](evidence/classic-winmm-core-r1/result.json) [Classic](evidence/classic-winmm-classic-r1/result.json) [WAV Classic](evidence/classic-winmm-classic-r1/wave.json) |
| DirectSound PCM | Full, Classic, Core y Core PIC, QEMU TCG 256 MiB | El buffer secundario avanzó el cursor y terminó en los cuatro. AC97 capturó 196–202 ciclos identificables de 441 Hz. Core pasó el reintento con la misma imagen tras un fallo al crear la ventana. Full salió con código 0 y su marcador se reconstruyó del serial por interferencia de la telemetría. [Core](evidence/classic-directsound-r1/core-retry/result.json) [Classic](evidence/classic-directsound-r1/classic/wave.json) [Core PIC](evidence/classic-directsound-r1/core-pic/wave.json) [Full](evidence/classic-directsound-r1/full/serial-reconstruction.json) |
| Instaladores Windows | Fixtures disponibles | Cobertura actual pendiente |
| EventLog bajo demanda | Core compilado, QEMU TCG, prefijo existente a 256 MiB y nuevo a 512 MiB | El SCM lo arrancó explícitamente y el PE salió con código 0 en ambos. El prefijo nuevo requirió reintentar tras el bloqueo 1055. Las API antiguas de reporte devolvieron éxito mediante los stubs de Wine. [Prefijo existente](evidence/internal-eventlog-probe-core-r1/result.json) [Prefijo nuevo](evidence/resume-2026-11-29/eventlog-fresh-retry-verified/result.json) |
| Hilos, handles y archivos Win32 | Full, Classic y Core, QEMU TCG 512 MiB | El mismo PE verificó ocho hilos con 128 MiB de reserva total, 512 eventos de Windows y una escritura de 4 MiB con flush y mapeo privado. Las tres variantes salieron con código 0. [Full](evidence/classic-heavy-full-r1/result.json) [Classic](evidence/classic-heavy-classic-r1/result.json) [Core](evidence/classic-heavy-core-r2/result.json) |

No se descargó software comercial. No se encontró directorio `media/installers`
en esta copia del workspace durante la inspección inicial. Buscar otros medios
locales con autorización existente antes de pedirlos; la presencia de un nombre
en un README no prueba disponibilidad ni licencia. Usar probes sintéticos para
APIs ausentes de la batería, indicando que no certifican Word, juegos u Office.

Los fixtures nuevos están en `tests/userland/wine_directdraw_smoke.c` y
`tests/userland/wine_directsound_smoke.c`. Se compilan para i386 con
`i686-w64-mingw32-gcc -std=c11 -O2 -s`. DirectDraw enlaza con
`-lddraw -ldxguid -luser32` y DirectSound con `-ldsound -luser32`. Se
preparan con `classic-stage-baseline.py --guest-exe` y se ejecutan con
`classic-boot-baseline.py`. Para audio, el runner admite `--capture-ac97`
y `wine_audio_report.py --last-seconds 10` verifica el tramo final del WAV.

El ajuste DirectDraw validado para el fixture es `renderer` de tipo
`REG_SZ` con valor `gdi` en
`HKCU\Software\Wine\AppDefaults\classicwin.exe\Direct3D`. La traza debe
confirmar la selección del backend y la lectura de los 65.536 píxeles.
El fixture lee superficies fuera de pantalla en memoria de sistema.
Ese backend está orientado a DirectDraw 2D y deshabilita el soporte 3D
para el ejecutable al que se aplica.

La traza del backend automático en Core PIC con Mesa 3.5 llegó a
`match_fbo_tex_update()` y ejecutó `glTexImage2D`. La siguiente
llamada al FBO no resuelto saltó a la dirección cero. La primera
versión del parche omitía esa prueba aislada. La revisión de
`0014-classic-wined3d-guard-fbo-probe.patch` valida la extensión y los
puntos de entrada requeridos antes de ejecutar los probes de quirks.
Si están incompletos, se rechaza el adaptador OpenGL. DirectDraw puede
usar su adaptador 2D existente. La revisión forma parte del conjunto
común de parches de Wine 11 para Full, Core y Classic. En el ensayo
de la primera versión, `DirectDrawCreateEx`, `Lock`, `Blt` y el
readback de 65.536 píxeles pasaron con salida 0 y renderer automático.
[Control](evidence/resume-2026-11-29/ddraw-gl-trace/result.json)
[Módulo de prueba](evidence/resume-2026-11-29/ddraw-gl-guard-stage/artifacts.json)
[Readback y salida del invitado](evidence/resume-2026-11-29/ddraw-gl-guard/verification.json).

Half-Life cargó sus DLL y reprodujo el mismo fallo con `-soft` en el
control. Su menú usa DirectDraw antes de iniciar el motor de juego.
Tras recompilar WineD3D, el adaptador OpenGL incompleto devolvió error y
DirectDraw continuó por 2D. Se probó el menú, la selección de dificultad
y la carga de la escena inicial de Black Mesa, sin override GDI en el
registro. La copia manual arranca el juego por `INICIAR.BAT` en
`/SYSTEM/WINE/Sierra/Half-Life` con los argumentos verificados
`-soft -window -w 640 -h 480`. Sigue pendiente probar partidas largas,
pantalla completa, OpenGL, Direct3D y hardware físico.
La repetición con `INICIAR.BAT` también llegó a la escena inicial.
Los ensayos del juego terminaron al vencer el plazo del runner con la
partida todavía abierta. La evidencia de progreso es la captura del
menú y de la escena de Black Mesa.
Con el mismo WineD3D y renderer automático, el probe DirectDraw
verificó 65.536 píxeles y salió con código 0.
[Resultados de Half-Life](evidence/halflife-whpx-2026-11-29/result.json).

El runner de la primera ejecución esperaba el marcador de fallo del
control y agotó el plazo tras el resultado positivo del invitado.
La repetición con el marcador corregido falló antes de la detección
de FBO al crear una ventana. Ese fallo de inicialización sigue abierto.
[Repetición](evidence/resume-2026-11-29/ddraw-gl-guard-verified/serial-observations.log).

Classic PIC r2 completó la misma prueba automática a 256 MiB, con
`ARB_fragment_shader` ausente y salida 0 tras el readback.
[Runner Classic](evidence/resume-2026-11-29/ddraw-classic-media-r2/result.json)
[Traza Classic](evidence/resume-2026-11-29/ddraw-classic-media-r2/serial-observations.log).

La prueba ampliada de Classic PIC r2 también pasó `DirectDrawCreate`,
superficie primaria y asociación de clipper. `BltFast` conservó el píxel
protegido por clave de color y copió el segundo píxel. Se creó y asoció
una paleta de 8 bits y se releyó su entrada 42.
[DirectDraw ampliado](evidence/resume-2026-11-29/graphics-ddraw-extra-r2/serial-observations.log).

Otro ensayo en Classic PIC r2 verificó pantalla completa exclusiva
a 640×480×16, llenado del buffer de atrás, `Flip`, lectura del píxel
en el frente y restauración de superficies y modo original.
[Modo y flip](evidence/resume-2026-11-29/graphics-ddraw-display-r2/serial-observations.log).

El probe de OpenGL de función fija pasó en Classic PIC r2 con VGA
std. Mesa 3.5 expuso OpenGL 1.2 y el readback de dos triángulos
superpuestos verificó la profundidad con un píxel verde y cero error.
Una ejecución previa registró el error 1400 al configurar el pixel
format. En Core PIC, el probe D3D9 abrió una ventana y devolvió
`no-adapter` tras detectarse la ausencia de `ARB_fragment_shader`.
[OpenGL 1.2](evidence/resume-2026-11-29/graphics-gl-r2/serial-observations.log)
[Error previo](evidence/resume-2026-11-29/opengl-fixed-function/result.json)
[D3D9](evidence/resume-2026-11-29/graphics-d3d9-r2/serial-observations.log).

WordPad de Wine 11 en Classic PIC r2 abrió un RTF con negrita, leyó su
texto desde RichEdit, agregó texto y guardó. El probe verificó el
contenido y el control RTF de negrita en el archivo de 222 bytes,
cerró el editor, lo abrió de nuevo y comprobó el texto nuevo.
[WordPad](evidence/resume-2026-11-29/wordpad-classic-r2b/serial-observations.log).

Cada prueba futura debe registrar: hashes de imagen/kernel/runtime/prefijo,
acciones y datos comprobados, perfil/componentes, DLL observadas, memoria,
tiempos, CPU, gráficos/audio y estabilidad. No clasificar un fallo del fixture
como fallo previo de Notepad ni atribuir fallos preexistentes a una optimización.
