# Ventanas GPU: captura incremental y bloques residentes

El usuario informó bajo rendimiento con la primera imagen de composición GPU.
La revisión encontró dos costes confirmados en código, aunque sin una nueva
medición de FPS en la Dell:

1. `gui/compositor.c` promovía cada cambio de contenido a un repintado completo.
   `gui/gpu_compositor.c` limpiaba la escena, copiaba el fondo completo y capturaba
   y comparaba cada ventana entera, aunque la presentación GPU estuviera recortada.
2. Si una textura completa no cabía en VRAM, los bloques de la ventana se subían
   otra vez en cada presentación. Un tamaño lógico de 800 × 600 requiere una
   textura POT de 1024 × 1024 (4 MiB), un coste importante junto al framebuffer
   de 1400 × 1050 (aproximadamente 5,6 MiB, sin contar alineación del pitch).

## Cambios

- `gui_gpu_compositor_incremental()` permite conservar la región de daño en el
  compositor cuando las capas del escritorio ordinario ya están inicializadas.
  El primer cuadro y los cuadros con viewports conservan la captura completa.
- `gui_gpu_compositor_begin_frame()` conserva los píxeles de la escena fuera del
  daño y mantiene vivas las cachés de ventanas visibles que no se repintaron.
- `gui_gpu_compositor_capture_background()` copia sólo el clip pintado.
- `gui_gpu_compositor_capture_window()` actualiza directamente la sombra de la
  ventana, compara sólo el clip y conserva los píxeles restantes; evita limpiar
  y copiar otra imagen completa. Una captura inicial incompleta no permite
  reutilizar una ventana como si estuviera completa.
- `gui_gpu_compositor_reuse_window()` permite reutilizar una textura durante un
  desplazamiento cuando el contenido y la apariencia siguen siendo compatibles.
  Otros pedidos de repintado mantienen su comportamiento conservador.
- `gpu_present_window_tiles()` conserva hasta 32 texturas de bloques de 128 × 128
  entre todas las ventanas: como máximo 2 MiB de píxeles de bloques, además de
  otras superficies existentes. Los bloques sin espacio siguen usando streaming.
  Sólo un bloque residente nuevo o modificado vuelve a transferirse; los bloques
  se liberan junto a la caché de su ventana. No hay caché persistente de fallos
  global: un bloque cuya asignación falló continúa por streaming durante esa
  vida de la ventana.
- Se evita dibujar otra vez el título ya incluido en la textura de ventanas
  ordinarias y se recorren sólo los bloques del fondo/overlay que tocan el daño.
- El log `[GUI:GPU:UI]` agrega `background_pixels`, `window_pixels`,
  `resident_tiles`, `tile_uploads` y `tile_hits`.

Controles y contenido de aplicaciones conservan su rasterización inicial en CPU.
Se mantiene el espejo en RAM para clientes existentes y recuperación por CPU.
No se modifican temporizaciones LCD ni la secuencia de cambio de modo corregida.

## Validación y comparación reproducible

`tests/graphics/test_gpu_incremental_capture.py` compila las funciones de captura
y presentación de bloques de producción con un backend simulado, usando ASan y
UBSan. Comprueba que un daño de seis píxeles visita seis píxeles del fondo y de
la ventana, preserva lo restante, no sube contenido idéntico, conserva cachés
visibles, rechaza reutilizar capturas incompletas y reutiliza/invalida/libera
bloques residentes. Esto comprueba comportamiento y volumen de trabajo en ese
caso; no mide el coste de ejecutar comandos en la ATI.

En la Dell, comparar ambas imágenes en la misma resolución y profundidad:

1. Abrir la misma ventana estática, mover sólo el cursor durante diez segundos.
2. Arrastrar la ventana durante diez segundos y repetir con una ventana grande.
3. Actualizar un control o texto pequeño repetidamente durante diez segundos.
4. Repetir con dos ventanas solapadas, minimizarlas/restaurarlas y comprobar
   fondos, menús y bordes. Cambiar la resolución y repetir para comprobar que
   las cachés se reconstruyen.

Conservar los logs y comparar deltas por cuadro de los contadores nuevos y los
tiempos de composición/presentación del monitor de rendimiento. Un bloque que
no cambia debe aumentar `tile_hits` sin aumentar `tile_uploads`; su primer uso
es un cuadro de calentamiento y debe excluirse de la medición de estado estable.
La mejora de FPS y la estabilidad física siguen pendientes de prueba en hardware.

Salida nueva: `build/gui-gpu2-2026-11-01/`. Kernel, Vision y drivers se compilan
juntos; las imágenes nuevas se generan sobre fluid2, conservando las anteriores.
