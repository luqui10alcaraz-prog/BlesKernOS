# Intel 852/855 — segunda fase, 23 de noviembre de 2026

Se conservan los cambios previos y la [primera fase](INTEL_GEN2_2026-11-23.md).
No se certifica hardware físico ni se aumentan los niveles 2D/3D. La imagen
normal mantiene el cursor software. Artefactos, hashes, comandos y salidas:
`build/intel-gen2-phase2-2026-11-23/validation/`.

## Comparación de implementación

| Área | Primera fase | Segunda fase |
|---|---|---|
| Ventanas opacas residentes | Composición texturada, seis vértices y estado 3D | BLT directo entre superficies para copia 1:1 opaca, con clipping y pitches distintos |
| Estado de triángulos | Estado completo en cada llamada pública | Reutilización por target/texture/flags; BLT, reset y fallo lo invalidan |
| Presentación de daño | Subía cada rectángulo, incluidos solapamientos | Cobertura disjunta exacta antes de subir/copiar; lista acotada y fallback al original |
| Asignación GGTT | Primera extensión suficiente | Extensión libre de mejor ajuste; conserva huecos grandes para render targets |
| Solicitud imposible | Podía descartar staging antes de fallar | Rechaza tamaños mayores que la arena sin descartar esa caché |
| Desactivación con timeout | Retenía páginas, sin marcar siempre DMA incierta | Marca fallo antes de restaurar el ring; no permite reutilización posterior del motor |
| Cursor físico | Investigación | Implementación i85x opcional, compilada y probada con MMIO simulado; apagada por defecto |
| Diagnóstico | Info/test/surface/reset | `gfxdiag bench`, identificación de ruta, cursor y trazas de copias residentes/estado reutilizado |
| Fixture 8 bpp | Ejecutado erróneamente a 32 bpp | Perfil Stage2 aislado `--boot-bpp 8`, manteniendo las comprobaciones originales |

Dos comparaciones estructurales verificadas en host e i386, **no tiempos GPU**:

- Triángulo de tres vértices: paquete inicial de **56 DWORDs**, siguiente draw
  compatible de **16 DWORDs**. No extrapolar esa proporción a un lote grande.
- Dos rectángulos de 17×12 con intersección de 10×6: antes se solicitaban
  **1632 bytes**, ahora se suben **1392**, con imagen y padding idénticos.

## Operaciones y conexión con las aplicaciones

`gma3_composite` aprovecha la interfaz que ya usan el compositor y los viewports.
No se creó una API paralela ni se alteraron otros drivers. El blitter admite
fuente y destino residentes diferentes, XRGB/ARGB8888 compatibles físicamente,
desplazamiento entero, tamaño 1:1, nearest, opacidad 255 y tinte blanco. Se
recortan origen y destino conjuntamente. No hay descarga/subida CPU en esa copia.

No se deduce opacidad del nombre XRGB ni de un flag de ventana: se conserva una
región rectangular cuyo **alfa físico** es 255. Cada palabra subida se clasifica
en la misma pasada en que se escribe, evitando releer un buffer mutable o GGTT
sin caché. El padding POT queda fuera de la prueba. Un upload transparente o
rasterización arbitraria invalida conservadoramente esa prueba. Clear opaco y
copia opaca pueden extenderla sin leer píxeles. Hay un coste CPU de clasificación
durante uploads 3D; su balance de rendimiento físico sigue pendiente.

Esto beneficia capturas opacas de ventanas y tiles/fondos ya residentes. Una
ventana movida puede reutilizar su captura anterior. Las rutas existentes de
daño, oclusión, repintado expuesto, minimización y restauración se conservan.
Escalado, rotación, filtros lineales, transparencia y tintes usan la composición
texturada anterior o el fallback existente. No se pretende composición alfa
general con el motor 2D. La copia solapada en el framebuffer conserva staging
por fila y sus barreras; no se usa BLT directo entre regiones aliasadas.

Mesa/TinyGL reciben la mejora de estado cuando no intervienen cambios de
bindings/flags ni BLT. Cada draw sigue terminando antes de devolver el mutex.
El draw reutilizado conserva MI_FLUSH con invalidación de lectura antes de
los vértices: uploads CPU de textura no dejan cachés antiguas. No se anuncian
ORDERED_SUBMIT, extensiones GL, shaders ni formatos nuevos.

Balls/Pipes/Jelly y juegos nativos que alcanzan esas interfaces pueden usarlas;
transformaciones, clipping y lógica de escenas siguen en CPU. No se cambiaron
sus escenas ni se certificaron FPS. Los viewports escalados o con alfa conservan
su ruta anterior. No se añadió un renderer nativo nuevo de Quake/Quake II.

Wine OpenGL conserva GLX → Mesa 3.5 → GFX3D para estados compatibles. GDI y
DirectDraw conservan TinyX/CPU y presentación del escritorio. La mejora de un
quad opaco o de estado no elimina readback/XPutImage ni importa superficies
Wine al compositor. No se incorpora Direct3D ni Gallium Intel ficticio.

## Memoria, sincronización y revisión de estabilidad

- Arena compartida de 8 MiB, 64 slots y páginas reservadas del ring/scratch sin
  cambios. Best fit reduce algunas fragmentaciones; no es compactación ni
  permite mover superficies que estén referenciadas por comandos GPU.
- Staging conserva su prioridad de caché descartable ante una asignación Mesa.
  Reset 3D conserva las superficies 2D. Handles no se reciclan y no se cambian
  offsets de asignaciones vivas. El test de huecos comprueba la elección exacta.
- No se añadió otro framebuffer ni una sombra completa de pantalla. La unión
  de daño usa hasta 32 rectángulos y almacenamiento de pila acotado. Si no cabe
  la fragmentación, procesa la lista original: no pierde píxeles ni ensancha daño.
- Se mantiene la exclusión común 2D/3D/CPU, el orden upload-antes-de-BLT y la
  finalización síncrona. Esta fase reduce paquetes/subidas redundantes, no las
  esperas públicas. Batching entre llamadas de distintos clientes necesita un
  contrato adicional; no se habilitó a ciegas.
- Timeout de envío, fence o desactivación pone el motor en cuarentena. Las
  páginas potencialmente referenciadas quedan fijadas y no se promete un reset
  transparente. El test ejecuta las funciones de desactivación y fallo de
  producción con MMIO simulado y comprueba retención, no sólo un stub de éxito.
- Se preservan conversiones CPU a 8/16/24 bpp y fill/copy anteriores a 16/32.
  Las superficies nuevas siguen siendo Gen2 32 bpp. No se modificaron drivers
  ATI, VirtIO o VMware. La única ampliación compartida de GUI habilita consultar
  el cursor Intel bajo su gate opcional y se compila también dentro de Vision.

Revisión final de código: límites/aritmética, pitches, formatos, opacidad,
aliases, pool, propiedad, reset, cache de estado, fallos y rutas de fallback.
La revisión y las pruebas de software no sustituyen la validación del portátil.
Ante DMA incierta, reiniciar y conservar el log: no contar esa sesión como
medición válida ni dar por segura una recuperación física no comprobada.

## Cursor opcional

Limitado a PCI `8086:3582` Gen2. Datos físicos de 64×64 ARGB premultiplicado,
padding transparente, alineación de 4096 bytes (supera los 256 de i85x), hotspot,
signos de posición, visibilidad y selección del pipe adoptado del firmware.
No se usa un offset GGTT como dirección física. El driver conserva la conversión
identidad de direcciones físicas que ya usa para sus buffers DMA en x86.

Antes de modificar la imagen se desactiva el plano y se esperan dos vueltas
del contador de línea, con timeout. Después se vacía caché CPU y se programa
CNTR → POS → BASE. Fallos de avance/readback restauran registros y dejan cursor
software. El buffer se conserva fijado porque el cursor se engancha a vblank,
independientemente de que el ring esté inactivo: hasta ~20 KiB por instancia
experimental hasta reiniciar. Se rechaza apropiarse de un cursor firmware
activo asociado a otro pipe.

Se compiló `INTELGMA-CURSOR.DVR`, pero **no se instala en la imagen normal**.
No hay prueba visual física de bordes alfa, actualización, posición o restauración.
El compositor sólo usa la flecha stock; esquemas especiales, trails y cursores
personalizados conservan su política software anterior.

## Benchmarks y fallos observados

`gfxdiag bench` opera fuera de pantalla, 128×128, 64 iteraciones por caso:
CPU RAM fill/copy/scroll entre buffers/triángulo Z16 y sus operaciones GPU
admitidas. GPU copy/scroll requieren las capacidades de composición anunciadas;
se omiten cuando faltan. Usa un único source y target por sesión, y source
textura sin Z innecesario. Espera fences y comprueba readback; el tiempo medido
excluye ese readback. Una prueba host que no rasteriza triángulos debe terminar
en FAIL aunque sus BLTs sí produzcan imágenes correctas: esa prueba pasa.

El reloj ACPI PM se inicializa/verifica explícitamente. Muestras sin reloj,
demasiado largas para evitar wrap ambiguo o por debajo de resolución se marcan
no resueltas. El primer intento QEMU del fixture gfxbench falló por reloj aún
no inicializado; su log permanece en `qemu/64m-std-smoke-gfxbench/`. Se corrigió
la inicialización y el runner integra además resolución/ruta en `smoke_pass`,
sin aceptar sólo el marcador final de la aplicación.

Son tiempos de pared, incluidos envío/esperas; CPU RAM y GGTT tienen condiciones
de memoria distintas. No representan CPU time, utilización CPU, FPS de juegos
ni una comparación aislada de ancho de banda físico. Para escritorio usar además
Monitor de rendimiento/benchmark detallado: pantalla completa, cuatro esquinas,
movimiento, scrolling y protectores, guardando mediana/p95/p99 cuando estén
disponibles. Para CPU usar el profiler existente en un intervalo comparable.

La prueba 8 bpp original se conserva: exige VESA 800×600×8 y comprueba RGB332.
Con `--boot-bpp 8` pasó y el log confirma pitch 800 y rojo/verde/azul correctos.
Por tanto el fallo 32 bpp anterior era una configuración incompatible del
fixture, no evidencia de un defecto de conversión. El arranque normal sigue
prefiriendo 32 bpp, con los fallbacks anteriores; el perfil de prueba es separado.

Validación final: ocho suites host PASS, los dos drivers compilados con warnings
como errores, kernel de 895020 bytes, Stage2 de 4096 y Vision compilados. BFS4
y contenido de driver/Vision verificados en las imágenes. En QEMU/TCG, VGA
estándar y 64 MiB pasaron los fixtures instalados `raster` (11 pintados) y
`gfxbench`, además del framebuffer con perfil 8 bpp. Evidencia final en
`qemu-validated/`; los hashes de las fuentes coinciden con la compilación.
El resumen conjunto está en `build/intel-gen2-phase2-2026-11-23/release-review.json`;
su estado es validación software aprobada y validación física pendiente.

Un lote QEMU de 64 operaciones registró estos tiempos, **sólo CPU emulada**:

| Caso RAM 128×128 | Tiempo total de pared |
|---|---:|
| Fill | 2084 µs |
| Copia | 2459 µs |
| Scroll entre buffers | 2486 µs |
| Triángulo con Z16 | 1842 µs |

Los tres fixtures se ejecutaron en paralelo; estos valores no son una línea
base controlada de rendimiento. El log identifica `software/no-active-GFX3D`
y `GPU SKIP`. No hay medición GPU Intel ni del CPU físico TravelMate.

Reproducir las pruebas de arranque, cada una sobre un clon:

```sh
python3 tests/kernel/run_ram_smoke.py --base build/intel-gen2-phase2-2026-11-23/validation/travelmate250-test.img --ram 64 --smoke --fixture gfxbench --installed --out build/intel-gen2-phase2-2026-11-23/qemu-validated
python3 tests/kernel/run_ram_smoke.py --base build/intel-gen2-phase2-2026-11-23/validation/travelmate250-test.img --ram 64 --smoke --fixture raster --installed --out build/intel-gen2-phase2-2026-11-23/qemu-validated
python3 tests/kernel/run_ram_smoke.py --base build/intel-gen2-phase2-2026-11-23/validation/travelmate250-test.img --ram 64 --smoke --fixture framebuffer --boot-bpp 8 --out build/intel-gen2-phase2-2026-11-23/qemu-validated
```

## Reproducir y probar en TravelMate

```sh
python3 tests/graphics/run_intel_gen2_validation.py \
  --out build/intel-gen2-phase2-2026-11-23/validation \
  --base build/intel-gen2-2026-11-23/validation/travelmate250-test.img
```

Compila driver normal y experimental con `-Wall -Wextra -Werror`, kernel,
Stage2 y Vision; ejecuta ocho suites host, incluidas variantes i386 y
ASan/UBSan. Genera ATA y USB separadas e instala/verifica **driver y Vision**,
además del kernel/Stage2. `result.json` registra hashes y comandos exactos.

Imagen habitual: `validation/travelmate250-usb.img`; ATA:
`validation/travelmate250-test.img`. Primero probar esta variante sin cursor
experimental. Guardar `pci`, `gfxdiag info`, `gfxdiag test`, `bootlog` y una
sesión de `gfxdiag bench`. Exigir los PASS de admisión 2D/3D/textura antes de
atribuir operaciones a GPU. Capturar las trazas `resident BLT copies` y
`state-cache hits`; incluyen trabajo de admisión, por lo que se comparan deltas.

Probar ventanas opacas superpuestas, exposición, movimientos repetidos, scroll,
menús, resize/minimizar/restaurar, preview/salida de protectores y reset 3D.
Comprobar que imágenes con alfa/escalado/tinte conservan aspecto. Repetir con
presión de memoria y verificar fallback sin stale handles ni corrupción.

Para A/B usar copias idénticas de la imagen de segunda fase y cambiar únicamente
el driver: el de primera fase está en
`build/intel-gen2-2026-11-23/validation/INTELGMA.DVR`. La ABI no cambió. Así ambos
tienen `gfxdiag bench` y el mismo kernel/Vision/configuración. Repetir al menos
diez lotes, descartar calentamiento y mantener resolución, escena y trazas
iguales. No comparar el tiempo de un script host con el benchmark del portátil.

Prueba opcional de cursor, sólo después de la variante normal, preparando una
copia offline (estos comandos generan archivos, no graban un dispositivo):

```sh
cp build/intel-gen2-phase2-2026-11-23/validation/travelmate250-test.img build/intel-gen2-phase2-2026-11-23/cursor-test.img
python3 tools/bfs4_update.py build/intel-gen2-phase2-2026-11-23/cursor-test.img /SYSTEM/DRIVERS/INTELGMA.DVR=build/intel-gen2-phase2-2026-11-23/validation/INTELGMA-CURSOR.DVR
python3 tools/build_usb_image.py build/intel-gen2-phase2-2026-11-23/cursor-usb.img build/intel-gen2-phase2-2026-11-23/cursor-test.img build/mbr.bin
```

Verificar `hardware-cursor=1`, movimientos en cuatro bordes, hotspot, alfa,
ocultar/mostrar por transiciones de estilo, cambio a cursor software y apagado.
El bit indica disponibilidad: exigir también el log `[INTELGMA:CURSOR]` de
definición y comprobar la flecha visible para confirmar el uso de esa ruta.
Un readback de registros no certifica esos píxeles. Ningún dispositivo físico
se escribió o dio por validado durante este trabajo.

## Referencias primarias

- [Linux v6.12, cursor i85x: dirección física, alineación, pipe y secuencia](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_cursor.c).
- [Registros de cursor v6.12](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_cursor_regs.h).
- [Registros DSL y configuración de pipe](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/i915_reg.h).
- [Mesa i830 histórico](https://github.com/notaz/mesa/blob/mesa-7.11/src/mesa/drivers/dri/i915/i830_vtbl.c) y
  [flush Gen2](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/gt/gen2_engine_cs.c).

No se copiaron workarounds/comandos de generaciones posteriores para anunciar
capacidades Gen2. Permanecen pendientes las mediciones GPU físicas, Wine/juegos
reales y la prueba visual del cursor opcional por el usuario.
