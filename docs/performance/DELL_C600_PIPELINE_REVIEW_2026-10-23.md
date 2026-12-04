# Dell C600: revision del recorrido grafico y comparacion con sistemas libres

Revision posterior a `dell-raster-fix`, 23 de octubre de 2026. Las cifras
fisicas disponibles siguen siendo las dos mediciones de 8-9 FPS. No hay
nueva ejecucion de esta version en la Dell. Esta revision no certifica todo
el SO: analiza el recorrido de repintado, bibliotecas, compositor, esperas,
presentacion y las interacciones con almacenamiento/memoria relevantes.

## Comparacion y decisiones

| Parte | Referencia primaria consultada | Hallazgo en BlesKernOS y accion |
|---|---|---|
| Dibujo de aplicaciones | [SerenityOS LibGfx/Painter.cpp](https://github.com/SerenityOS/serenity/blob/master/Userland/Libraries/LibGfx/Painter.cpp) | LibGfx rasteriza en el bitmap de la aplicacion. NGS reenviaba incluso rectangulos/lineas al kernel. Ahora seis primitivas usan el rasterizador compartido localmente para almacenamiento privado; la superficie directa conserva el camino serializado. |
| Publicacion | [SerenityOS LibGUI/Window.cpp](https://github.com/SerenityOS/serenity/blob/master/Userland/Libraries/LibGUI/Window.cpp) y [WindowServer/Compositor.cpp](https://github.com/SerenityOS/serenity/blob/master/Userland/Services/WindowServer/Compositor.cpp) | La separacion entre backing store, dano y composicion ayuda a identificar nuestro error: una solicitud de contenido aun inexistente generaba dano del contenido viejo. Ahora las solicitudes de clientes ya publicados conservan content_repaint y el dano se publica al completar la captura. |
| Presentacion por regiones | [Linux DRM/KMS](https://docs.kernel.org/gpu/drm-kms.html) | KMS representa dano como una lista de regiones del framebuffer. Nuestro fallback esperaba retrace para cada rectangulo. Ahora todas las regiones del lote comparten una espera, conservando conversion, shadow y recuperacion de flip fallido. Esto no implementa KMS ni atomic modesetting. |
| Esperas y scheduler | [Linux mutex-design](https://docs.kernel.org/locking/mutex-design.html) y [RT-mutex design](https://docs.kernel.org/locking/rt-mutex-design.html) | Linux tiene espera suspendida y mecanismos de herencia de prioridad. Nuestros mutex ceden con task_yield, que ademas suelta/restaura dominios. No es equivalente. No se sustituyo ese protocolo por un mutex copiado: cambiaria semantica de reentrada y orden de locks. La revision reduce entradas a esos locks durante dibujo, pero no elimina el bloqueo global VFS del frame. |
| ATI Rage128 | [Linux aty128fb.c](https://github.com/torvalds/linux/blob/master/drivers/video/fbdev/aty/aty128fb.c) | Se contrastaron familias soportadas y separacion entre framebuffer/registros y sincronizacion del motor. No hay un nuevo log fisico que permita confirmar driver activo, WC o ruta de subida en la Dell. No se alteraron registros ni esperas del motor basandose en una identificacion supuesta. |
| Memoria de video | [Linux x86 PAT](https://docs.kernel.org/arch/x86/pat.html) | PAT y MTRR interactuan; importa evitar alias con tipos incompatibles. Se conserva la politica previa de WC limitado a VRAM y registros UC, sin extender WC a todo el BAR ni prometer activacion fisica. |
| USB UHCI | [Linux uhci-q.c](https://github.com/torvalds/linux/blob/master/drivers/usb/host/uhci-q.c) | Linux liga el retiro a frames del controlador y separa finalizacion de callbacks del lock de su cola. Se conservan los dos frames de retiro, barreras y recuperacion de BOT existentes. No se eliminan SYNC ni diario para ganar FPS. La arquitectura de colas/IRQ de Linux no se puede trasladar como ajuste aislado. |

Las referencias son fuentes oficiales consultadas en esa fecha; los enlaces
siguen sus ramas publicas. Se compararon responsabilidades e invariantes, sin
copiar implementaciones de esos proyectos al repositorio.

## Cambios concretos

1. `sdk/lbs/surface_raster.c` y generacion LBS: clear, fill_rect, draw_rect,
   draw_line, draw_polyline y draw_xrgb se ejecutan en CPL3 sobre buffers
   prestados privados. Se reutiliza `gui/raster.inc`, sin otro algoritmo de
   clipping. El limite publico de polilineas sigue siendo 64 puntos. NGS
   mantiene los imports host anteriores y las firmas, por lo que los clientes
   existentes conservan la resolucion de simbolos y el fallback. Texto,
   imagenes con alfa, widgets y llamadas al hardware no se trasladaron aqui.
   Los helpers internos tienen nombres privados y no sustituyen los exports
   GUI historicos de otras bibliotecas.

2. `bk_gui_window_invalidate`: con contenido asincronico ya publicado solicita
   una nueva pintura sin marcar como nuevos los pixeles viejos. No borra dano
   previo de controles o geometria. Primera pintura, streaming, callback local
   del servidor y modo directo de <=16 MiB conservan el camino anterior.
   Preparar contenido atiende content_repaint aunque dirty sea falso; un fallo
   de cola conserva la solicitud. Finalizar una captura publica dano y conserva
   nuevas solicitudes recibidas mientras se pintaba, sin convertirlas en otra
   composicion prematura.

3. `vision_ipc_notify_work`: notifica solicitudes y publicaciones de clientes.
   Un bit persistente bajo el lock de IPC conserva avisos anteriores a armar
   la espera; prepare/commit conserva los que llegan despues. Native GPU usa
   el mismo aviso. No se duerme con dominios GUI/GFX en bk_vision_ipc_wait.

4. `gui/gfx.c`: cada lote de regiones comparte el estado de retrace, incluso
   si falla page flipping. Las llamadas individuales siguen sincronizando.
   La cuantizacion se aplica una vez a los rectangulos finales, DESPUES de
   unirlos: asi incluye los pixeles adicionales del rectangulo envolvente.
   No se afirma que esperar una vez elimine tearing si la copia tarda mas
   que el retrace. ATI present_buffer sigue usando su driver.

## Verificacion

- `tests/lbs/test_surface_raster.py`: codigo real PIC de 32 bits, ASan/UBSan,
  12000 operaciones comparadas con el rasterizador del kernel; origen,
  clip, pitch, guardas, copia/escalado y fallback directo. Cero llamadas host
  para almacenamiento privado. Verifica exports fuertes del NGS.LBS real e
  imports del fallback.
- `tests/graphics/test_present_batch.py`: salida y shadow identicos al
  presentar separadamente, una espera por lote en 8/16/24/32 bits, fallback
  sin shadow, driver, flip y fallo de flip, y cobertura de cuantizacion tras
  fusionar regiones.
- `tests/kernel/test_vision_ipc.py`: 800 solicitudes concurrentes, cancelacion,
  replies obsoletas y avisos antes de prepare, durante prepare y antes de
  commit. Comprueba que los avisos de contenido no necesitan un slot IPC.
- `test_window_invalidation.py`, `test_window_content_pipeline.py` y
  `test_vision_native_cadence.py`: contenido solicitado sin presentacion vieja,
  invalidacion durante callbacks, fallo de cola, dano visual existente,
  primera pintura, memoria reducida, cadencia y publicacion.
- Regresiones de overdraw (3000 escenarios), shell damage/cache y limpieza de
  upcalls. Se actualizo el modelo de ventana de test_gui_content.py, que no
  incluia los campos compact_content/content_staging del codigo previo; sus
  comprobaciones de almacenamiento y RGB332 pasan nuevamente.

Artefactos y resultados de integracion: `build/dell-pipeline-fix/`.
El benchmark sigue dibujando el mismo contenido; no se acelero su puntuacion
reduciendo su carga. Menos cuadros duplicados puede cambiar GUI FPS sin
representar menos pinturas nuevas del cliente: comparar tambien callbacks
completados, su tiempo y los intervalos, no solo FPS de presentacion.

## Limites que siguen abiertos

La adquisicion global TASK/VFS/GUI/GFX en bk_vision_frame_begin sigue pudiendo
acoplar el escritorio con E/S. Quitar VFS sin revisar los accesos y el orden
de las llamadas del shell introduciria carreras/inversiones. No se afirma
haber eliminado ese problema ni haber implementado prioridad heredada.

La copia fisica de pantalla de ~24 ms deja poco margen para 30 FPS cuando
cambia toda la pantalla. La nueva ruta local y la eliminacion de trabajo
prematuro son mejoras verificables de trabajo, no una prueba de 30 FPS.
Se necesita probar esta imagen en la Dell y guardar PERF1/2/3.TXT, junto con
el driver/resolucion informados, para decidir si domina dibujo, esperas o VRAM.

## Primera integracion y variabilidad

La imagen de desarrollo paso 20 casos USB, con TXT persistente de 15190 bytes,
4 FPS, pintura cliente promedio de 117 ms y composicion promedio de 100567 us.
La primera ejecucion de la imagen final paso los mismos controles (TXT de
14868 bytes), pero dio 1 FPS, pintura de 170 ms y composicion de 344379 us,
con un maximo de composicion de 3080615 us. Esto NO demuestra una mejora.
El anfitrion mostro carga elevada y uso de swap; eso es un posible factor,
no una explicacion demostrada de cada pausa. Se conservan ambas ejecuciones
(`test-usb-development` y `test-usb`), sin descartar el resultado desfavorable.

## Imagen y pruebas funcionales finales

- USB: `build/dell-pipeline-fix/bleskernos-usb-dell-pipeline-fix.img`,
  806354944 bytes (769 MiB).
- SHA-256: `dd2fdb2b4c74a7fba1ccfc4791dfde8770dfce17b3cf877dd6612b779a4be2e4`.
- El kernel embebido y todos los payloads se comprobaron contra los binarios
  compilados; evidencia en `image-verification.json` y `SHA256SUMS`.
- `test-windows` y `test-smp`: ambas integraciones pasaron. Clientes reales
  enlazados con NGS.LBS, ventana antigua y compacta, movimiento, colores en
  captura, entrada de raton y 196745 bytes persistentes. Pentium III con una
  CPU y qemu32 con dos CPU respectivamente. Captura Pentium III inspeccionada.
- `regression-summary.json` registra las diez regresiones aprobadas;
  `test-summary.json` separa exito funcional de rendimiento no verificado.
- Solo se borraron los discos temporales de pruebas despues de comprobar
  persistencia; se conservan imagenes distribuibles, informes, logs y capturas.

Para la prueba fisica, grabar esta imagen en el pendrive, arrancar la Dell,
ejecutar tres veces el monitor en las mismas condiciones y guardar
`/PERF1.TXT`, `/PERF2.TXT` y `/PERF3.TXT`. No se escribio ningun pendrive fisico
desde este entorno. Las versiones anteriores siguen disponibles para comparar.

## Comparacion consecutiva final, sin QEMU simultaneos

Mismo runner y carga, Pentium III/256 MiB/USB UHCI. Primero imagen anterior
`dell-raster-fix` (`baseline-usb`), despues imagen final (`repeat-usb`).
Ambas pasaron los 20 casos y guardaron el TXT persistente. Se conservan
comandos, logs, informes, estado del anfitrion y `comparison.json`.

| Indicador | Anterior | Nueva |
|---|---:|---:|
| Intervalo observado, ms | 3040 | 3110 |
| GUI FPS | 5 | 5 |
| Cuadros del compositor | 18 | 16 |
| Pinturas cliente completadas | 12 | 16 |
| Pintura cliente promedio, ms | 197 | 163 |
| Pintura cliente maxima, ms | 450 | 360 |
| Espera maxima para solicitar repintado, ms | 590 | 230 |
| Intervalo maximo entre callbacks, ms | 540 | 330 |
| Composicion promedio, us | 27698 | 20405 |
| Composicion maxima, us | 139389 | 37750 |
| Presentacion promedio, us | 11561 | 11677 |

Hay mas contenido nuevo completado en un intervalo parecido, con el mismo
FPS redondeado del compositor. Es coherente con eliminar presentaciones de
contenido anterior, pero una pareja de ejecuciones no demuestra causalidad
ni estabilidad. La repeticion nueva NO reprodujo el 1 FPS inicial; no se
elimina ese dato ni se atribuye su causa exclusivamente al anfitrion.
No se demostro alcanzar 30 FPS ni resolver las pausas fisicas de la Dell.
