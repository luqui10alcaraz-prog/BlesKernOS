# Dell C600: rechazo de comandos de caché durante el montaje

## Diagnóstico de la nueva foto

La foto de recuperación identifica la etapa que faltaba:

```text
[BFS4:JOURNAL] imagen portable dev=usb0 image_end=1574912 device_sectors=4030464
[USB:SYNC] fallo dev=usb0 lun=0 sense=0x5/0x20/0x0
[BFS4:MOUNT] fallo dev=usb0 partition=2048 stage=clean-checkpoint-write ... readonly=0
```

UHCI informa cero errores de lectura. La geometría del diario ya se acepta y
la validación de metadatos llega hasta el checkpoint de limpieza. El montaje
escribe ese checkpoint porque la imagen estaba marcada dirty; el callback USB
rechaza completar la escritura al no poder confirmar la política de caché.
Sense 5/20/00 identifica un comando no soportado. La foto no identifica por sí
sola cuál de las consultas de caché fue la última en fallar.

La política anterior exigía SYNCHRONIZE CACHE o una página que probara WCE=0.
Era demasiado estricta para medios antiguos que completan WRITE pero no
implementan esos comandos opcionales. Por eso una raíz BFS4 válida terminaba
en recuperación. Omitir sólo el checkpoint inicial no solucionaría las
siguientes escrituras de archivos y del diario.

## Corrección

La capa SCSI compartida por UHCI/OHCI/EHCI:

- Mantiene SYNCHRONIZE CACHE para los dispositivos que lo implementan.
- Consulta MODE SENSE(6)/(10), la página de caché y las páginas disponibles.
- Distingue WCE=0 confirmado de una **suposición de write-through por
  compatibilidad** cuando no se anuncia control de caché.
- Sólo llega a esa suposición tras respuestas explícitas de comando/campo no
  soportado o respuestas completas sin página de caché. La decisión se guarda
  durante esa conexión y se reinicia al volver a detectar el medio.
- Sigue rechazando errores de comunicación/lectura/escritura, sense de error
  de medio, respuestas truncadas o malformadas y protección de escritura.
- Conserva el rechazo si se anunció WCE=1; una consulta posterior no soportada
  no puede convertir esa caché conocida en write-through.
- Reconoce también la página RBC 6, cuyo bit WCD tiene sentido inverso a WCE.

El log distingue `cache WCE=0` de `cache no anunciada; asumiendo write-through`.
Las respuestas de MODE SENSE no soportadas y WCE=1 quedan identificadas.

Esta suposición de compatibilidad sigue el criterio predeterminado del
[controlador SCSI de Linux v6.12, sd_read_cache_type](https://github.com/torvalds/linux/blob/v6.12/drivers/scsi/sd.c#L2841).
La implementación es propia y más restrictiva ante errores de transporte o
respuestas dañadas. No demuestra que un dispositivo sin información de caché
sea inmune a pérdida de alimentación; acepta como terminadas las escrituras
que el medio confirma. CRC, validación y protocolo de diario BFS4 se conservan.

## Reproducción y pruebas

`tests/storage/test_bfs4_usb_legacy_cache.py` ejecuta BFS4 y la política SCSI de
producción sobre un medio simulado que acepta READ/WRITE y rechaza SYNC y
ambas variantes MODE SENSE con 5/20/00.

Con el encabezado anterior guardado en `build/dell-usb-cache-fix/usb_msc_scsi_before.h`
reproduce exactamente `stage=clean-checkpoint-write` y falla el montaje. Con
la corrección monta, conserva el archivo original, escribe 196745 bytes,
sincroniza, vuelve a montar y comprueba los bytes persistidos y los metadatos.

```sh
# Reproducción anterior: salida no cero esperada.
python3 tests/storage/test_bfs4_usb_legacy_cache.py \
  --scsi-header build/dell-usb-cache-fix/usb_msc_scsi_before.h

python3 tests/storage/test_bfs4_usb_legacy_cache.py
python3 tests/storage/test_usb_msc_media.py
python3 tests/drivers/test_uhci_bot_scsi_failure.py
make -j4 build/kernel.bin build/stage2.bin
```

El test BOT ejecuta el transporte UHCI real con DATA STALL en ambas variantes
MODE SENSE. Verifica que se conserva el CSW/sense, no se hacen resets por un
comando no soportado, se aprende la compatibilidad una vez y WCE=1 sigue
bloqueando esa alternativa. El test SCSI verifica además respuestas
malformadas, protección de escritura, errores de medio/transporte, caché sólo
visible al pedir todas las páginas y reinicio de la decisión al detectar el
medio nuevamente.

Las evidencias están en `build/dell-usb-cache-fix/`: `before.log`, `after.log`,
`media.log`, `bot.log`. La prueba virtual `piix4/` usa Intel 8086:7112 y
4030464 sectores de 512 bytes para arranque, escritorio e I/O. `piix4-final/`
comprueba el arranque BIOS y montaje de la imagen final exacta; su resultado
incluye el hash de kernel.

## Imagen

`build/dell-usb-cache-fix/bleskernos-usb-dell-cache-fix.img`, 806354944 bytes.
Mantiene los programas y las correcciones anteriores; las imágenes previas
se conservan. `SHA256SUMS` e `image-verification.json` registran la imagen y
el kernel/stage2 incorporados. No se modificó ningún dispositivo físico.

La política anterior fue demasiado estricta para el comportamiento observado.
Esta revisión corrige ese caso reproducido; falta comprobar la nueva imagen
en el pendrive real de la Dell.
