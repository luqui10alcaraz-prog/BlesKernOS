# Optimización de Vision y entrada — 28 de octubre de 2026

Esta etapa reduce tráfico de memoria de composición y corrige la espera entre
cuadros. Los cambios parten del árbol de trabajo existente y conservan las
modificaciones anteriores. No se hicieron commits. No hay mediciones nuevas
en la Dell física ni una afirmación de aumento de FPS.

## Cambios

1. `gui/windows.c`, `window_content_regions()`,
   `gui_window_paint_cached_content()` y `gui_window_paint_stream_content()`:
   se omiten los píxeles de contenido que cubrirá una ventana opaca superior.
   Se elige la mayor intersección y se resta con hasta cuatro regiones disjuntas.
   Funciona con cachés ARGB, RGB332 y streaming escalado; preserva el rectángulo
   original del escalado. Una cobertura total evita todas las lecturas de ese
   contenido. Las capturas GPU mantienen el recorrido completo. No se cambian
   callbacks, publicación, buffers, invalidación, widgets ni menús.

   Una cobertura menor al 25% conserva la copia secuencial para evitar partir
   filas por un ahorro pequeño. Es una heurística conservadora, no un umbral
   óptimo demostrado para cada CPU. La búsqueda tiene costo lineal en las
   ventanas superiores; no asigna memoria y no consulta la escena GPU para la
   última ventana. El frame continúa protegido por los locks existentes.

2. `system/services/vision_cadence.h` y `vision_engine.c`:
   se acumulan fracciones de período en unidades enteras. A 100 Hz, 30 FPS
   alternan separaciones de 3/4 ticks; antes se usaban siempre tres ticks,
   equivalentes a 33,3 FPS como límite de planificación. Se conserva la fase,
   se descartan períodos perdidos y se permite como máximo un cuadro vencido.
   Se considera también el tiempo de render antes de esperar. Con daño pendiente
   se espera hasta el próximo plazo en lugar de consultar cada tick.

   Esto corrige el límite solicitado y reduce consultas; no vuelve más rápida
   una pintura que ya necesita más de un período. Las esperas de reposo y el
   polling de fences nativos mantienen su política anterior. El header forma
   parte de las dependencias explícitas del objeto de Vision en `Makefile`.

3. `kernel/drivers/input/keyboard.c`, `evt_push()`, y
   `kernel/drivers/input/mouse_core.c`, `mouse_publish_state()`:
   la publicación de entrada avisa al evento de Vision. Antes de este cambio,
   ampliar la espera gráfica podía demorar la detección de teclado/mouse,
   porque se consultaban por sondeo. La cola y la coalescencia de movimiento
   siguen conservando sus reglas; los avisos se hacen fuera del lock del mouse.

   `kernel/api/vision_ipc.c`, `vision_ipc_notify_work()`, agrupa notificaciones
   mientras está activo el bit persistente de trabajo pendiente. Así evita un
   recorrido de tareas por cada paquete de movimiento. La espera prepare/check/
   commit conserva los avisos anteriores y concurrentes al armado de la espera.
   Sin servidor activo no se recorre el scheduler para notificarlo.

No se quitaron dominios TASK/VFS/GUI/GFX, ni esperas de seguridad de ATI/UHCI,
ni se alteraron el allocator, el reparto de RAM o la frecuencia del PIT.
Esas intervenciones requieren medir contención, duración con IRQ deshabilitadas
y rutas activas en la Dell antes de modificar propiedad y sincronización.

## Verificación reproducible

Desde WSL/Linux, en la raíz del repositorio:

```sh
make -f Makefile -j2 build/kernel.bin build/system/services/vision.o build/stage2.bin
python3 tests/graphics/test_window_content_occlusion.py
python3 tests/kernel/test_vision_cadence.py
python3 tests/kernel/test_vision_engine_pacing.py
python3 tests/kernel/test_vision_input_wakeup.py
python3 tests/kernel/test_mouse_queue.py
python3 tests/kernel/test_vision_load_fairness.py
python3 tests/kernel/test_vision_resources.py
python3 tests/kernel/test_heap_realloc.py
python3 tests/kernel/test_c600_paths.py
python3 tests/desktop/test_desktop_interaction.py
```

Las diez pruebas pasan. Las cuatro nuevas ejecutan los helpers, publicadores
o pasos de producción, con ASan/UBSan. Incluyen:

- 12.000 composiciones comparadas con un pintor de referencia por píxel:
  formatos, escalado, pitch con padding, clipping, ventanas ocultas/minimizadas,
  cachés incompletos y fallback GPU.
- Cadencia durante dos minutos simulados a 50/100/250/300/1000 Hz, wrap del
  contador, largos períodos sin pintar y multiplicación que necesita 64 bits.
- Paso real de Vision con entrada/IPC anticipados, render lento, captura GPU
  incompleta y espera únicamente después de liberar el frame.
- Avisos antes/durante prepare y antes de commit; coalescencia de 500 paquetes
  de movimiento en una señal de tarea mientras el trabajo sigue pendiente.

Dos tests antiguos necesitaron reparaciones de sus harnesses:
`test_vision_resources.py` y `test_mouse_queue.py` ahora renombran sus mocks
sin redefinir los tipos declarados por los headers reales. `test_c600_paths.py`
calcula sus transferencias cortas/fallidas a partir del lote de producción,
en lugar de suponer lotes antiguos de 8 KiB. No cambió el transporte USB.

El `make` predeterminado encuentra una referencia previa a `mk/gallium.mk`,
ausente en este árbol. La compilación indicada usa explícitamente el Makefile
principal. No se declara validada la construcción completa de todas las
aplicaciones/ports mediante el wrapper incompleto.

## Trabajo eliminado: resultados y límites

| Caso determinista | Anterior | Actual |
|---|---:|---:|
| Caché de 40×25 completamente cubierto | 4.000 bytes copiados | 0 |
| Mismo caché cubierto a la mitad | 4.000 bytes copiados | 2.000 |
| RGB332 o streaming, cobertura de la mitad | 1.000 píxeles procesados | 500 |
| 100 segundos simulados, daño continuo, 100 Hz/30 FPS, sin avisos externos | 10.000 consultas por tick | 3.000 esperas hasta plazo |

La última comparación describe la política de espera aislada, no las vueltas
totales de un escritorio real: IPC, entrada y capturas pendientes pueden
despertarlo antes. Estos conteos no son porcentajes de reducción de CPU ni
un benchmark de ancho de banda o de FPS en la Dell.

## Integración y artefactos

Se compiló código de 32 bits para Pentium III. El kernel resultante ocupa
878.636 bytes; Vision, 289.980 bytes. Stage 2 ocupa 4.096 bytes y se verificó
su checksum contra el kernel correspondiente.

Pruebas QEMU TCG aprobadas con `tests/kernel/run_ram_smoke.py --smoke`:

| Configuración | Resultado |
|---|---|
| Pentium III, una CPU, 256 MiB, VGA estándar | Escritorio, asignaciones/liberación, 256 ciclos de contexto gráfico, aplicaciones y modos 8/16/24/32 bits: PASS |
| qemu32, dos CPU, 64 MiB, VGA estándar | Mismos controles, scheduler SMP y memoria limitada: PASS |
| Pentium III, una CPU, 128 MiB, arranque USB/UHCI | Escritorio y dos lecturas de 1 MiB verificadas por checksum: PASS |
| Pentium III, una CPU, 256 MiB, entrada inyectada por QMP | Presión/liberación de tecla y movimiento del mouse PS/2 recibidos por el cliente: PASS |

Se inspeccionó la captura del escritorio de la ejecución Pentium III.
Estas máquinas no emulan la ATI Mobility M3 y no certifican sus tiempos.

Evidencia en `build/optimization-2026-10-28/`:

- `host-tests.json` y logs de cada test.
- `qemu-final-p3/256m-std-smoke/` y `qemu-final-smp64/64m-std-smoke/`:
  resultados, logs y capturas.
- `qemu-final-usb/`: arranque UHCI y lecturas verificadas. La diferencia entre
  sus dos tiempos de lectura no se presenta como una mejora de esta revisión;
  son pasadas consecutivas que pueden aprovechar cachés.
- `qemu-final-input/`: prueba de entrada mediante la fixture denominada
  `usbinput`, usada aquí con los dispositivos PS/2 predeterminados de QEMU.
- `summary.json`: diez pruebas host y cuatro integraciones aprobadas.
- `kernel.bin`, `stage2.bin`, `vision.o`: componentes apareados.
- `bleskernos-ata-optimization.img` y `bleskernos-usb-optimization.img`:
  candidatas separadas de las imágenes habituales, con el nuevo kernel y Vision.
- `image-verification.json`: hashes, tamaños, verificación de los componentes
  embebidos y hash idéntico de la imagen fuente antes/después de empaquetar.
- `package_candidate.py`: reproducción del empaquetado a partir de los tres
  componentes apareados de ese directorio. No instala nada en un disco físico.

El primer intento de integración, conservado en `qemu-p3/`, no arrancó porque
usó Stage 2 con el checksum anterior. Se reconstruyó el cargador; las dos
ejecuciones `qemu-final-*` usan el par verificado. El empaquetador exige esa
correspondencia para no distribuir la combinación fallida.

## Comparación física pendiente

En la Dell, mantener resolución, profundidad, driver, fuente de alimentación,
ventanas y medio de arranque. Conservar los TXT originales y hacer cinco
ejecuciones alternadas de baseline/candidata. Medir por separado contenido
nuevo, composición y presentación; comparar pausas además de FPS.

Para el recorte, usar una ventana animada descubierta, cubierta a la mitad y
completamente cubierta; después mover/cerrar la superior y verificar que se
restaura todo el contenido. Para la cadencia, observar 60 segundos de animación
y repetir con entrada continua y E/S. No interpretar el límite corregido de
30 FPS como una regresión frente al antiguo límite nominal de 33,3 FPS: la
carga útil y las latencias deben compararse por separado.
