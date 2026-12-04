# Dell Latitude C600: revisión del montaje USB tras las fotos

## Lo que muestran las fotos

El kernel registra `usb0` con **4030464 sectores de 512 bytes**, sin protección
contra escritura. La lista PCI identifica el USB Intel **8086:7112**, UHCI
PIIX4. Hay aproximadamente 178 MiB de RAM libre. El kernel ya arrancó y el
fallo ocurre antes de cargar el escritorio, durante el montaje de la raíz.

Los fallos usb1..usb9 corresponden a nombres sin dispositivo. No existe en
esas fotos un error numérico de montaje «-9»: lo visible es el retorno booleano
`false` tras agotar los candidatos. No aparecen las lecturas del MBR, la tabla
de particiones ni la causa interna del rechazo de usb0. Por ello no se puede
atribuir todavía el fallo físico a uno de los casos siguientes.

La shell activa es `programs/shell.c`, con builtins de recuperación, y no
`kernel/console/shell.c`. Los comandos externos como `ls` necesitan el volumen
que no pudo montarse. La indicación anterior de comandos mezcló ambas shells.

## Fallos de código reproducidos y cambios

### Partición BFS4 etiquetada como FAT

`fat_try_mount_device` sólo probaba BFS4 dentro de una partición MBR si su tipo
era 0x83. Una BFS4 íntegra etiquetada 0x0C o 0x06 quedaba sin montar aunque
estuvieran correctos el contenido, el diario y la geometría. El tipo MBR es
una indicación y no constituye una firma del sistema de archivos.

Ahora los candidatos FAT/BFS4 válidos se prueban con ambos controladores.
Se conservan las comprobaciones de flags, desplazamiento y tamaño MBR, y
la validación completa de diario, CRC y metadatos BFS4. No se reinterpretan
particiones con límites inválidos.

El test `test_usb_bfs_partition_probe.py` extrae el selector de producción e
incluye el controlador BFS4 real. Su opción `--baseline` usa el selector de
HEAD y reproduce el rechazo; el código corregido monta tipos 83/0C/06 y
verifica los datos originales. También rechaza flags y límites inválidos.
Evidencia: `build/dell-usb-followup/partition-before.log` y `partition-after.log`.

### Un medio acepta identificación pero rechaza lecturas grandes

INQUIRY y READ CAPACITY no prueban que el dispositivo acepte READ(10) de
32 KiB. La carga de metadatos BFS4 hace solicitudes de hasta 124 KiB, que la
capa USB divide en comandos de 32 KiB. Un rechazo de estos comandos causaba
el fallo completo del montaje aunque las lecturas pequeñas funcionaran.

Ahora, tras fallar un comando de lectura, se reduce el número de bloques
hasta un bloque nativo y se recuerda el límite durante esa conexión. Se
sobrescriben todos los bytes de una lectura fallida antes de devolver éxito;
los fallos persistentes siguen siendo errores. Las escrituras fallidas no se
reintentan dividiéndolas, porque pueden haber modificado parcialmente el medio.

`test_bfs4_usb_small_reads.py` monta el controlador BFS4 real a través de la
política SCSI real sobre un puente simulado que rechaza más de 4 KiB y ensucia
el búfer antes de fallar. Se comprueban la tabla de inodos, los metadatos y
los bytes del archivo. El test SCSI adicional verifica que el límite aprendido
se reutiliza y que no se divide una escritura fallida.

### Sincronización de caché y MODE SENSE

Una imagen BFS4 marcada dirty puede necesitar escribir un checkpoint durante
el montaje, después de validar los metadatos. Por ello una incompatibilidad de
escritura/sincronización también puede producir `false` antes del escritorio.

Si SYNCHRONIZE CACHE es rechazado, la política consulta la página de caché para
probar WCE=0. Antes sólo consultaba MODE SENSE(6) para SCSI transparente. Ahora
prueba MODE SENSE(10) si la primera variante devuelve explícitamente Illegal
Request por comando/campo no soportado; también admite la alternativa inversa
para RBC. No se omite un flush ante un error de transporte ni ante WCE=1, ni
se interpreta una respuesta incompleta como caché deshabilitada. El test SCSI
reproduce un puente que sólo implementa MODE SENSE(10), con WCE=0 y WCE=1.

### DATA STALL sin bytes en UHCI

El transporte confundía un DATA STALL con un timeout si no había llegado
ningún byte y reiniciaba BOT antes de leer el CSW. Esto podía borrar el
REQUEST SENSE necesario para distinguir un comando no soportado de un error
de disco, e impedir la alternativa MODE SENSE(10).

Ahora se limpia el halt y se lee el CSW incluso con cero bytes. Command Failed
conserva el sense; un CSW perdido/inválido sigue causando recuperación y un
reintento acotado. `test_uhci_bot_scsi_failure.py` ejecuta el BOT UHCI real y la
política SCSI real: comprueba DATA STALL, MODE SENSE(10), rechazo de WCE=1 y
recuperación acotada cuando falta el CSW.

### Diagnóstico automático

El montaje informa `stage=journal`, `superblock`, `metadata-read`,
`inode-validation`, `integrity`, `clean-checkpoint-write`, etc., junto con el
dispositivo y la partición. Se imprimen los límites MBR seleccionados y los
fallos de sincronización con sense/ASC/ASCQ. Se omiten los intentos de montar
usb1..usb9 si esos dispositivos no están registrados, evitando desplazar el
error útil fuera de la pantalla de recuperación.

## Validación e imagen

Se ejecutaron:

```sh
python3 tests/storage/test_usb_bfs_partition_probe.py
python3 tests/storage/test_bfs4_usb_small_reads.py
python3 tests/storage/test_usb_msc_media.py
python3 tests/drivers/test_uhci_bot_scsi_failure.py
python3 tests/storage/test_bfs4_device_capacity.py
python3 tests/storage/test_journal.py --larger-device --sector-cuts
python3 tests/storage/test_recovery.py
python3 tests/storage/test_super_checkpoint.py
make -j4 build/kernel.bin build/stage2.bin
```

Pasaron los tests de montaje, integridad y los **786 cortes de escritura por
sector** sobre un dispositivo de mayor capacidad. Se preservan los arreglos
de capacidad de la revisión anterior.

La prueba QEMU utiliza un controlador `piix4-usb-uhci`, un disco USB con
exactamente 4030464 sectores y una BFS4 etiquetada 0x0C. Su comando y log
están en `build/dell-usb-followup/piix4-fatlabel/`. Verifica arranque desde
USB, escritorio listo, lectura/escritura de 196745 bytes y comprobación
independiente de los bytes persistidos. La revisión final añade una comprobación de arranque BIOS y montaje de la
imagen exacta en `piix4-final/result.json`, con su hash de kernel. La emulación no reproduce las
particularidades eléctricas ni el firmware del pendrive físico.

Imagen preparada: `build/dell-usb-followup/bleskernos-usb-dell-revision2.img`.
Mide 806354944 bytes, cabe en el medio fotografiado y conserva los programas
y las mejoras de rendimiento anteriores. Las imágenes anteriores se
mantienen. No se modificó ningún pendrive físico. Su verificación de kernel y
stage2 está en `image-verification.json`, dentro del mismo directorio.

Estos cambios corrigen casos comprobados que encajan con el punto del fallo.
La causa exacta del rechazo en la Dell sigue sin estar demostrada por las fotos.

## Actualización posterior

La nueva foto identifica `clean-checkpoint-write` y sense 5/20/00. El rechazo
por caché no anunciada se corrige en la [revisión de caché USB](DELL_C600_USB_CACHE_2026-10-23.md),
que reemplaza la política estricta de esta revisión.
