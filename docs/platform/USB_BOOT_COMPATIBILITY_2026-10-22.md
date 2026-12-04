# Arranque USB y montaje en medios de distinta capacidad

## Fallo reproducido

El pendrive de la Dell tiene 2 GB. La imagen USB anterior mide 806354944
bytes (769 MiB). El diario BFS4 guardaba el tamaño del dispositivo donde se
preparó la imagen y exigía igualdad exacta al montar. Después de grabarla en
un pendrive más grande, el diario válido se rechazaba; el kernel terminaba
en recuperación al no encontrar un sistema de archivos montable.

La reproducción anterior al arreglo está en
`build/usb-compat/before-capacity-repro.json` y
`build/usb-compat/before-kernel-capacity.log`. La primera usa la imagen real
sobre un dispositivo virtual más grande; la segunda ejecuta el controlador
BFS4 de producción. Las pruebas anteriores usaban un disco virtual del tamaño
exacto de la imagen y no cubrían esta condición.

Esto demuestra un fallo compatible con lo informado. No permite identificar
con certeza la línea «false-9» ni confirmar qué ocurrió en la Dell sin su log
completo. No se encontró un código de montaje que se pueda interpretar como
«error -9» a partir de ese texto.

## Cambios

- El diario acepta un dispositivo mayor cuando contiene todo el volumen.
  Conserva el límite del sistema de archivos al guardar nuevos checkpoints.
  Mantiene CRC, doble cabecera, límites de los registros de recuperación y
  rechazo de dispositivos truncados.
- Las herramientas de imágenes aplican la misma regla. Al envolver una imagen
  ATA en MBR, trasladan las dos cabeceras inactivas; rechazan un diario activo
  o dañado antes de generar la salida.
- Se evita explorar 242 sectores de diario vacío al probar un MBR como si
  fuera un volumen BFS4 sin particiones. Ayuda especialmente con USB 1.1.
- UHCI y EHCI comparten detección SCSI: espera de disponibilidad, Unit Attention,
  arranque de unidades que lo requieren, consulta de LUN y selección del primer
  medio disponible, READ CAPACITY(16) cuando es necesario y traducción de
  sectores nativos de 512 a 4096 bytes a la interfaz de 512 bytes del kernel.
- Los accesos parciales a sectores nativos usan lectura/modificación/escritura
  serializada para preservar los otros sectores. Se comprueban límites y
  protección de escritura.
- Se amplía la selección de configuraciones/alternativas BOT y subclases
  RBC, UFI y SFF-8070 además de SCSI transparente. No se mezclan endpoints
  de interfaces o alternativas distintas.
- OHCI publica almacenamiento BOT mediante su transporte genérico. UHCI/OHCI
  tienen ocho slots de medios en lugar de un medio por controlador UHCI.
  El montaje raíz considera los nombres usb0 a usb9.
- EHCI acepta respuestas cortas de metadatos y conserva REQUEST SENSE tras
  un CSW con Command Failed. La recuperación de endpoints no toma dos veces
  el mismo bloqueo. Los datos de bloques siguen requiriendo longitud exacta.
- Las escrituras UHCI también verifican SYNCHRONIZE CACHE. Si no está
  implementado, sólo se omite cuando MODE SENSE confirma expresamente WCE=0.
  Una respuesta corta incompleta no puede demostrar que la caché esté apagada.

## Validación

Se compilaron kernel y stage2 para Pentium III. Pruebas ejecutadas:

```sh
python3 tests/storage/test_bfs4_device_capacity.py
python3 tests/storage/test_journal.py
python3 tests/storage/test_journal.py --larger-device --sector-cuts
python3 tests/storage/test_super_checkpoint.py
python3 tests/storage/test_recovery.py
python3 tests/storage/test_usb_checkpoint_relocation.py
python3 tests/storage/test_usb_msc_media.py
python3 tests/drivers/test_ehci_completion.py
python3 tests/drivers/test_ohci_transport.py
```

El caso de mayor capacidad monta y escribe sobre un dispositivo de 16 GiB,
vuelve a montar en el tamaño original y rechaza truncarlo a 24 MiB. La prueba
sector a sector sobre el dispositivo mayor pasó 786 puntos de interrupción.
El test SCSI ejecuta los encabezados de producción con sanitizadores y verifica
sectores nativos, conservación de bytes vecinos, límites, espera/spin-up,
protección de escritura, caché y descriptores malformados.

El runner `tests/storage/run_usb_compat_boot.py` crea discos aislados de 2 GiB.
Cada caso exige escritorio, escritura y lectura de 196745 bytes y verificación
independiente de los bytes persistidos después de cerrar QEMU. El cierre de QEMU simula un corte de alimentación: se recupera cualquier
transacción de metadatos pendiente antes de la verificación externa. Los resultados
están en `build/usb-compat/<caso>/result.json`, junto al log y comando utilizado.
Los casos 4K y LUN1 usan usb-bot con scsi-hd explícito: en esta versión de QEMU,
las propiedades de tamaño de bloque de usb-storage no cambiaban el valor
informado por READ CAPACITY. Se comprueba el tamaño comunicado por el invitado.

Resultados comprobados en los archivos `result.json`:

| Caso | Resultado de almacenamiento |
| --- | --- |
| UHCI, 2 GiB, arranque BIOS USB | PASS |
| EHCI, 2 GiB, arranque BIOS USB | PASS |
| OHCI, 2 GiB, raíz USB | PASS |
| EHCI, 4K nativo, raíz USB | PASS |
| UHCI, 4K nativo, raíz USB | PASS |
| UHCI, LUN 1 con LUN 0 sin medio | PASS |
| UHCI, dos discos en puertos raíz | PASS |

Las pruebas OHCI, 4K y LUN1 cargan el kernel mediante un disco IDE de 2 MiB
sin sistema de archivos; la raíz y todas las escrituras viven en USB.
UHCI/EHCI de 512 bytes prueban también el arranque BIOS desde el propio USB.
Se reutiliza la parte de I/O del invitado de rendimiento. En una ejecución
UHCI bajo carga concurrente, la comprobación de disco pasó pero la creación
de ventanas adicional agotó su espera de IPC. Este runner comprueba montaje,
escritorio listo y persistencia; no certifica latencia de GUI. El log original
`build/usb-compat/uhci2g/boot.log` conserva ese fallo y queda pendiente medirlo
sin la carga concurrente y en hardware físico.

Las primeras pruebas USB 1.1 excedieron el límite de 200 segundos mientras
seguían cargando el escritorio. El runner permite 420 segundos; estos tiempos
bajo emulación concurrente no son mediciones de rendimiento de la Dell.

## Imagen y alcance

Imagen para grabar: `build/usb-compat/bleskernos-usb-compatible.img`.
Mantiene el conjunto instalado de programas y los arreglos de rendimiento
anteriores. No contiene el autostart de las pruebas. Las imágenes anteriores
y los dispositivos físicos no se modificaron.

El soporte ampliado cubre almacenamiento **Bulk-Only Transport**. EHCI conserva
un medio registrado simultáneamente; se selecciona el primer LUN disponible,
no se publican todos los LUN como volúmenes independientes. No se implementó
xHCI, UAS, soporte de hubs OHCI/EHCI ni un nuevo modo de arranque BIOS CHS.
El firmware debe poder cargar el kernel y la imagen debe caber en el medio;
el espacio adicional del pendrive no se incorpora automáticamente al volumen.
Falta la comprobación física en la Dell con su pendrive de 2 GB.

Si vuelve a entrar en recuperación, `disks`, `mount usb0` y `bootlog 80`
permiten distinguir detección USB, montaje y un fallo posterior del escritorio.
El diario ahora registra capacidad del dispositivo y geometría almacenada
cuando rechaza una cabecera.

Referencia del transporte: especificación oficial
[USB Mass Storage Bulk-Only](https://www.usb.org/sites/default/files/usbmassbulk_10.pdf).
