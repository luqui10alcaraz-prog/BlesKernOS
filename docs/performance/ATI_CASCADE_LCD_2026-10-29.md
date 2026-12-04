# Cascada/corrupción tras cambiar resolución: revisión LCD

Esta revisión sucede a `ATI_C600_2026-10-29.md`. El usuario confirma que el
arranque es estable y que el fallo aparece al cambiar hacia aproximadamente
1024×800 (posiblemente 1024×768; no se conoce el valor exacto). Describe escritorio
partido, movimiento vertical y, en otros modos, disolución hacia blanco. No hay
logs que demuestren una excepción de instrucción inválida de CPU/GPU: esa parte
de la descripción no debe darse por diagnosticada.

## Defecto confirmado y corrección

El driver usaba el catálogo de timings CRT cuando `r128_panel_mode()` no
encontraba un registro BIOS compatible. También volvía a programar ese reloj
y los timings al cambiar solamente la profundidad, aunque el LCD estuviera
funcionando con otro reloj de firmware. Un modo nominal de 800×600 del catálogo
no prueba que esos timings sean los del panel escalado de arranque.

Se corrigió la selección, no se añadieron repintados periódicos:

* LCD activo: otra geometría requiere un registro BIOS que el decodificador
  pueda validar. No se sustituye por un modo CRT genérico si falta el registro,
  está mal formado o describe una geometría expandida aún no soportada.
* El catálogo ofrecido aplica la misma regla que el cambio de modo. Una petición
  no validada se rechaza antes de escribir registros y conserva el modo anterior.
* Misma geometría del LCD, distinta profundidad: se conserva el reloj actual,
  los totales/sincronismos y el escalador. Se actualizan formato, pitch y DDA;
  no se ejecutan las rutinas de PLL, timings ni escalador.
* La ruta CRT mantiene su catálogo. No se fuerza un cambio a VESA.

La validación BIOS de LCD también se encuentra en
[R128DoValidMode de X11Libre](https://github.com/X11Libre/xf86-video-r128/blob/master/src/r128_driver.c).
La corrección conserva una política conservadora: **puede ofrecer menos modos,
incluso sólo la geometría de arranque**, si no hay timings BIOS compatibles.
Eso evita presentar como soportados modos que el driver no sabe programar.
Los registros expandidos necesitan una integración separada entre geometría
visible y física; no se reinterpretan a la fuerza como framebuffer lineal.

El defecto está demostrado en código y pruebas. **Todavía no está demostrado
que sea la única causa de la corrupción física reportada.** Un registro BIOS
aceptado por el parser tampoco sustituye la comprobación del panel real.

## Archivos y funciones

`kernel/drivers/graphics/ati_rage128_dvr.c`:

* Nuevas `r128_lcd_active()` y `r128_resolve_mode()`.
* `r128_list_modes()` y `r128_set_mode()` comparten validación.
* Nueva `r128_write_pixel_layout()` para cambiar formato/pitch sin sustituir
  los timings de un LCD que ya funciona.
* Los logs de solicitud usan `timing_source`: 0=catálogo CRT, 1=BIOS validada,
  2=timing LCD actual preservado. El log `applied` mantiene los registros reales.
* `R128_DIAGNOSTIC_CPU_PRESENT`, desactivado por defecto, permite construir el
  comparador descrito abajo. No modifica la ruta normal de presentación.

Pruebas actualizadas: `tests/kernel/test_ati_modeset.py` y
`tests/kernel/test_ati_scanout.py`. Nueva: `tests/kernel/test_ati_cpu_present.py`.
No se modificaron kernel, scheduler, allocator, Wine, TinyX ni Vision en esta
revisión. Las imágenes parten de la candidata anterior y reemplazan solamente
`/SYSTEM/DRIVERS/ATIR128.DVR`; no recompilan ni mezclan otros componentes del árbol.

## Pruebas

En `build/ati-cascade-2026-10-29/`:

* Ocho pruebas gráficas host pasaron, con ASan/UBSan en sus harnesses C.
* Un control negativo usa las funciones de catálogo/modeset de la candidata
  anterior: falla porque ofrece al LCD modos sin BIOS compatible. Con las
  funciones corregidas, la prueba pasa. Ver `previous-mode-catalog.log`.
* Se prueba explícitamente que el rechazo no escribe registros ni altera info;
  que un LCD cuyo reloj actual es 55 MHz conserva ese reloj al cambiar colores,
  en vez del reloj genérico de 800×600; y que un modo BIOS aceptado conserva
  su reloj de 72 MHz en vez de sustituirlo por el del catálogo.
* La rutina de formato/pitch conserva totales CRTC y stretch en 15 combinaciones
  de resolución/profundidad. Siguen pasando guardas de VRAM, clipping, rollback,
  reconstrucción de staging, PLL, RGB565 y GPU diferida.
* Se prueban 24 presentaciones completas/parciales por variante de presentación:
  origen con pitch acolchado, 8/16/32 bpp, clipping y guardas. Se exige adquirir
  el lock, esperar al motor antes de escribir y publicar la barrera de VRAM.
* Las dos variantes compilan para i386/Pentium III. Sus imports son un
  subconjunto de los usados por el driver anterior; no hay nuevos exports/ABI.
* Evidencia de arranque general: `qemu-guard/` y `whpx-guard/`. QEMU/WHPX usan
  otro adaptador; estas pruebas no ejecutan modeset del LCD ATI físico.

Los scripts `build_variants.py`, `run_tests.py`, `negative_control.py`,
`check_imports.py` y `package_images.py` conservan los comandos y verificaciones.
`drivers.json`, `host-tests.json` e `images.json` contienen resultados y hashes.

## Imágenes y procedimiento

Primero usar la candidata normal:

`build/ati-cascade-2026-10-29/bleskernos-usb-ati-lcd-guard.img`

Tiene la selección de modos corregida y conserva la presentación ATI normal.
Su equivalente ATA termina en `bleskernos-ata-ati-lcd-guard.img`.

Comparador opcional:

`build/ati-cascade-2026-10-29/bleskernos-usb-ati-lcd-cpu.img`

Comparte la misma corrección y el mismo kernel/Stage 2. Sólo su driver omite
staging y BitBlt en `r128_present_buffer()`, presentando RAM directamente a
scanout. Conserva lock, espera del motor y barreras. **No es una optimización ni
la reparación definitiva.** Cursor, fill y otras rutas 2D/3D siguen pudiendo usar
GPU; el comparador aísla la presentación normal del escritorio, no toda la GPU.
El arranque deja el marcador `[ATIR128:DIAG] CPU present`.

1. Arrancar la imagen `lcd-guard` y comprobar el escritorio en el modo inicial.
   Mantener el medio anterior para volver al arranque conocido.
2. Consultar los modos que ahora ofrece el panel. Si desaparece la resolución
   problemática, anotar ese resultado; no forzar el modo mediante otra ruta.
   Hará falta identificar/decodificar sus timings BIOS antes de habilitarlo.
3. Si sigue ofreciéndola, anotar la resolución y colores exactos antes/después.
   Comprobar por separado cambio de geometría y de colores, empezando cada vez
   desde el modo estable. Guardar TXT y logs `[ATIR128:MODE]` si están disponibles.
4. Si aparece blanqueo progresivo, volver a arrancar en el modo estable y no
   encadenar más modos sobre la pantalla corrupta.
5. Si persiste la partición sin blanqueo en un modo ofrecido, el comparador CPU
   permite contrastar la misma transición y carga. Si también falla, staging y
   BitBlt de esa ruta pierden fuerza como causa; siguen abiertos scanout/LCD,
   formato/pitch y compositor. Si sólo falla la presentación normal, investigar
   uploads, comandos y reutilización de staging. Ningún resultado por sí solo
   demuestra todos los detalles de la causa raíz.

Se verifican BFS4, payload del driver en ATA y USB, kernel/Stage 2 compatible e
idéntico al anterior, y hash sin cambios de la imagen origen. Las imágenes son
archivos nuevos; no se escribieron discos físicos ni se hicieron commits/push.
