# Intel 852/855: ampliación 3D y reducción de trabajo CPU

30 de octubre de 2026. Backend Gen2, PCI 8086:3582; no habilita el pipeline
3D Gen2 en Intel 915/945/965. Sólo se comprobó compilación, a pedido del usuario.
No se midieron FPS ni se ejecutaron las nuevas autopruebas en una Intel física.

Se conserva el modo del BIOS, PLL, LVDS, GGTT y la reserva de memoria.

- **Texturas en GPU:** un mapa lineal ARGB/XRGB8888, potencias de dos hasta
  2048 por eje sujeto a memoria disponible. MODULATE de color/alfa, coordenadas
  normalizadas, clamp/repeat por eje, nearest/bilineal e interpolación en
  perspectiva con reciprocal-W. No se añaden mipmaps nativos ni DECAL.
- **Alpha test:** ocho comparaciones y referencia de ocho bits.
- **Subimágenes:** `surface_upload_region` actualiza sólo la región indicada,
  comprobando bounds y pitch. MI_FLUSH invalida lectura antes de muestrear.
- **Memoria:** las texturas exclusivas no reservan Z16: una de 256×256 pasa
  de 384 a 256 KiB. Se rechaza dibujar en una textura sin destino, consultar
  Z inexistente o muestrear el mismo destino que se está dibujando.
- **Borrados GPU:** Z16 mediante XY_COLOR_BLT de 16 bits y cero de superficies
  completas, incluido padding, mediante blitter. Se evita escribir todos esos
  píxeles con CPU a través de GGTT sin caché. Color/Z en begin comparten espera.
- **Sincronización:** pending evita flush/sondeo MMIO sin comandos pendientes.
  Un timeout desactiva el motor; flush y present rechazan el estado DMA incierto.

- `intel_i830_3d.inc:gma3_draw`: programa el estado una vez por llamada y
  encadena paquetes de hasta 96 vértices sin textura o 54 texturados; espera y
  vacía la caché al finalizar, antes de soltar el mutex compartido con 2D.
  Buffer de pila de 1920 bytes, validación completa y fence completado.
  Por ejemplo, 3072 vértices pasan de 32 sincronizaciones completas a una.
- `intel_gma9xx_dvr.c:gma_blt`: las copias solapadas mantienen staging por fila
  y sus MI_FLUSH en el ring, pero esperan una vez al terminar el rectángulo,
  en lugar de una vez por fila. Fallos de envío/timeout desactivan aceleración.
- `gma_present`: las regiones RGB32 de ancho completo y pitch contiguo usan
  una copia del bloque. Las filas con padding y las conversiones conservan
  su recorrido anterior.

La prueba base de color/Z/blend sigue siendo obligatoria. Una autoprueba aparte
comprueba cuadrantes, perspectiva, bilineal, repetición, rechazo/aceptación alfa,
subimágenes y alpha opaco XRGB. Sólo si pasa se anuncian TEXTURES,
TEXTURE_REGION_UPLOAD y ALPHA_TEST. Un fallo de píxeles conserva el 3D básico;
un timeout del motor desactiva todo el backend. Los buffers que DMA pueda seguir
referenciando permanecen fijados. Son pruebas incluidas para la tarjeta al
arrancar, **no resultados obtenidos en esta revisión**.

La idea de agrupar comandos y completar en un límite de operación se contrasta
con Linux i915, en particular `gen2_emit_flush`, `gen2_emit_breadcrumb` y el
envío por ring. Es una adaptación propia al contrato síncrono de BlesKernOS,
como la ya usada en Rage128; no es un port del planificador de Linux ni una
eliminación de sus workarounds Gen2:

- https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/gt/gen2_engine_cs.c
- https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/gt/intel_ring_submission.c

Mapas, filtros, formato de vértices y combinadores se adaptaron de Mesa i830.
Se conserva el aviso MIT/Tungsten en el código. Copias consultadas en
`build/intel-gen2-fluid-2026-10-30/references/`:

- https://github.com/notaz/mesa/blob/mesa-7.11/src/mesa/drivers/dri/i915/i830_texstate.c
- https://github.com/notaz/mesa/blob/mesa-7.11/src/mesa/drivers/dri/i915/i830_vtbl.c
- https://github.com/notaz/mesa/blob/mesa-7.11/src/mesa/drivers/dri/i915/i830_texblend.c
- https://github.com/notaz/mesa/blob/mesa-7.11/src/mesa/drivers/dri/i915/i830_state.c

Verificación solicitada: sólo compilación mediante la regla real del Makefile,
con Pentium III/i386, `-Wall -Wextra -Werror`. Resultado y comando en
`build/intel-gen2-fluid-2026-10-30/result.json`; log en `compile.log` y módulo
en `INTELGMA.DVR`. Repetir con `python3` sobre `build_driver.py` en ese directorio.
El fixture host se adaptó al campo pending y las nuevas operaciones sin
ejecutarlo. No se ejecutan suites ni se actualizan imágenes existentes. El
beneficio en FPS y la corrección en hardware permanecen sin medir. No se anuncian
overlay, cursor, compositor GPU, multitextura o shaders nuevos.
