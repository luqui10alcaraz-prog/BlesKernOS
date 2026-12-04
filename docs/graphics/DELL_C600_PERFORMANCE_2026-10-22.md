# Primera corrección de rendimiento para la Dell C600 — 2026-10-22

Se corrigieron costes de composición/presentación, la selección de DMA y el
empaquetado USB. No se dispone aquí de la Dell: no se atribuyen FPS ni una
mejora física medida a estos cambios.

## Cambios

- El escritorio conserva hasta ocho regiones modificadas. Las regiones
  alejadas se componen y presentan separadamente, con espacio para los dos
  rectángulos del cursor. Al desbordar la lista se combina la región que menos
  amplía el área; no se descarta daño. Los callbacks del shell pendientes,
  las escenas GPU, errores y trails conservan la ruta de unión compatible.
  La lista y su limpieza por generación usan un lock compartido entre kernel
  y Vision. Los campos nuevos se agregan al final de `gui_desktop_t`.
- Las cachés ARGB del shell siguen publicándose mediante intercambio de
  buffers. Después sólo se sincroniza el clip modificado del buffer anterior:
  ambos conservan la misma imagen completa para la siguiente publicación.
  En modo indexado se expande/convierte únicamente el clip. Se incluyen los
  límites de los popups anteriores para restaurarlos correctamente.
- Se reserva PAT[1] para WC y se configura el mismo PAT en los AP antes de
  incorporarlos al scheduler. El driver ATI solicita WC exclusivamente para
  páginas de VRAM verificadas dentro de BAR0 prefetchable y fuera de BAR2.
  Los registros conservan UC. La operación rechaza RAM, rangos inválidos,
  procesos vivos, cambios posteriores al arranque SMP y CPU sin PAT.
  Se preservan los MTRR del firmware. Las escrituras a staging, texturas,
  color/Z, cursor y overlay tienen barreras reales antes del consumo por GPU.
  Referencias de arquitectura: [Intel SDM, volumen 3A, secciones 10.5 y 10.12](https://www.intel.com/content/dam/support/us/en/documents/processors/pentium4/sb/25366821.pdf),
  [documentación PAT de Linux](https://docs.kernel.org/arch/x86/pat.html).
- La activación DMA deja de depender del ancho PIO de QEMU. Para PIIX4 e
  ICH/ICH0/ICH2/ICH2M identificados explícitamente, y discos que anuncian
  UDMA2, programa UDMA2 y preserva los campos del otro dispositivo/canal.
  Si SET FEATURES falla restaura los registros. Conserva MWDMA2 para el
  modelo conocido de QEMU y el retorno PIO existente ante errores de E/S.
  Las PRD quedan alineadas a 16 bytes, sin cruzar límites de 64 KiB.
  Referencia de los campos del controlador: [Linux ata_piix.c](https://raw.githubusercontent.com/torvalds/linux/master/drivers/ata/ata_piix.c).
- Vuelven a seleccionarse los perfiles reducidos existentes por debajo de
  8/16 MiB; las máquinas con suficiente RAM conservan el escritorio normal.
- Se corrigió `build_usb_image.py`: al desplazar una partición BFS4 ya usada,
  sus encabezados de journal conservaban direcciones absolutas y tamaño del
  disco ATA anterior. Ahora replica el último checkpoint inactivo con la
  geometría USB y CRC actualizados en ambos bancos. Rechaza journal activo
  o corrupto antes de modificar la salida. El archivo fuente se conserva.

## Verificación

Compilados kernel, ambos drivers ATI, Vision, aplicaciones y clientes LBS.
El kernel generado ocupa **858.156 bytes**. Quedan los avisos anteriores de
funciones de Deskbar sin uso y `.note.GNU-stack`.

Pruebas host aprobadas:

- `tests/desktop/test_damage_cache.py`: cobertura de píxeles tras 1.000
  invalidaciones, desbordamiento acotado, fallback asíncrono/GPU, generaciones,
  200 clips alternados, popups y caché indexada. En el caso sintético de
  80×60 con clips de 3×3, la sincronización copia 7.200 bytes en vez de los
  3.840.000 de la preparación anterior. No es una medición de FPS.
- `tests/desktop/test_memory_profile.py`.
- `tests/storage/test_ata_physical_dma.py`: cinco IDs Intel, cuatro unidades,
  registros vecinos, fallo de comando y retorno de configuración, QEMU y
  rechazo de controladores/modos no soportados.
- `tests/graphics/test_framebuffer_cache.py`: selección de páginas WC/UC,
  PDE grandes/parciales, fallo de recursos y límites de la operación.
- `tests/storage/test_usb_checkpoint_relocation.py`: journal virgen/usado,
  dos bancos, fuente intacta y rechazo de transacciones activas/corrupción.
- Regresiones existentes de interacción del escritorio, cadencia de Vision,
  primera escena nativa, presentación sólo-color ATI y envío PIO ATI.

`tests/desktop/run_dell_performance_smoke.py` pasó en cuatro variantes QEMU:

| Variante | Verificación |
| --- | --- |
| Pentium III, 128 MiB, IDE | PAT habilitado, escritorio, repintados y movimiento de ventanas |
| Dos CPU, 256 MiB | AP online, inicialización PAT y escritorio concurrente |
| PIIX4, disco con nombre distinto de QEMU, PAT deshabilitado | Selecciona UDMA2 con PIO de 16 bits; fallback sin PAT |
| Pentium III, 128 MiB, arranque UHCI/USB | Montaje de la imagen con journal trasladado y escritorio |

En las cuatro variantes: escritura/lectura de **196.745 bytes**, comprobación
posterior de los bytes persistidos, actualizaciones de dos ventanas alejadas,
comprobación de sus colores en el scanout y entrada de mouse. Hay logs,
capturas y resultados JSON en `build/dell-performance/{p3,smp,piix4,usb}/`.

Además, el escritorio arrancó con 16 MiB. La prueba de 8 MiB llega a recovery:
la imagen instalada requiere una asignación contigua de 4 MiB para la tabla
BFS4 y el heap disponible es menor. La selección del perfil no soluciona esa
limitación del montaje; no se afirma soporte gráfico completo con 8 MiB.

## Artefactos y trabajo restante

Imágenes separadas en `build/dell-performance/`:

- `bleskernos-ata-dell-performance.img`
- `bleskernos-usb-dell-performance.img`

Los archivos normales ATA/USB se conservaron. `prepare_image.py` actualiza una
copia de la imagen ATA instalada sin eliminar archivos ni cambiar preferencias.
`payload-manifest.json` verifica 191 componentes; `SHA256SUMS`, `kernel.elf`,
logs de compilación y capturas acompañan las imágenes. Las pruebas usan copias
independientes; la imagen para la Dell no incluye su aplicación de prueba.

La presentación ATI de ventanas 3D todavía descarga color a RAM. No se retiró
el drenaje por draw ni se anunció composición GPU que el driver no implementa.
Eliminar ese recorrido requiere una siguiente modificación del compositor y
la propiedad de superficies, con validación física de visibilidad. WC mejora
la ruta de escritura elegida, pero los tiempos reales y el readback deben
medirse en la Dell antes de atribuirles el rendimiento restante.

Al arrancar la imagen nueva, conservar las líneas `[ATIR128.DVR] VRAM PAT=...`
y `[ATA] ... DMA ...`, junto con resolución y driver activo. La comparación
física posterior debe separar escritorio sin 3D, movimiento de ventanas y
aplicaciones 3D; los resultados de QEMU no certifican rendimiento de la ATI.
