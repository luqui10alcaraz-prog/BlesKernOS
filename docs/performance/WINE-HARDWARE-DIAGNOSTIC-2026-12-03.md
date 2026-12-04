# Diagnóstico de Wine 11 en equipos antiguos

La primera prueba física es el Acer TravelMate 250. Arrancar desde el USB de diagnóstico y medir Notepad. Después, si hay un disco IDE de pruebas disponible, repetir con la imagen ATA. El Dell Latitude C600 aporta una prueba de presión de memoria y el HP Compaq nc6400 permite observar el efecto de una CPU más rápida. Registrar la RAM utilizada en cada corrida. La política normal del lanzador exige más de 128 MiB, por lo que un rechazo en el Dell se registra antes de comparar tiempos de arranque.

## Medios y recuperación de registros

- `build/wine-physical-20261203/media-r5/diagnostic-usb.img` es una imagen de disco USB completa. Grabarla en un pendrive de pruebas identificado por modelo y capacidad. La grabación reemplaza su contenido. Elegir ese medio en el menú de arranque del Acer.
- `build/wine-physical-20261203/media-r5/diagnostic-ata.img` es la imagen RAW para un segundo disco IDE desechable o una VM. Mantener el disco habitual desconectado mientras se escribe y se prueba la copia ATA.
- `build/wine-physical-20261203/media-r6-ich4m/diagnostic-ata.img` es el candidato específico para repetir la prueba IDE del Acer si `pci` confirma `8086:24ca`. Medir R5 primero y R6 después, en el mismo disco de pruebas. Guardar `/ACERBOOT.TXT` y los registros de cada medio por separado. En R6, buscar la línea `[ATA] ata0: Intel 0x24ca DMA read/write enabled (UDMA2)` y posibles retornos a PIO. Si la línea no aparece, anotar el ID y `prog` del controlador y conservar el registro completo.
- `build/wine-physical-20261203/media-r5-lowram/` tiene las imágenes experimentales para 128 MiB. Probar esta variante en el Dell si dispone de esa memoria. Usar los medios R5 estándar en otros equipos y conservar el resultado de la guarda de memoria para 64 MiB o menos.
- `manifest.json` contiene los SHA-256. Se conservó el prefijo preparado Full PIC de la plantilla y se instalaron ambos puntos de entrada del lanzador con diagnóstico. Usar estas imágenes en los equipos de prueba locales. La imagen fuente y los perfiles instalados quedaron intactos.

Antes de iniciar Notepad, abrir Terminal y ejecutar

```text
meminfo
perfmon on
winelog start quiet
pci
winelog sample antes
```

Abrir el menú **Ejecutar…** e ingresar `/SYSTEM/WINE/WINDOWS/SYSTEM32/NOTEPAD.EXE`. Iniciar un cronómetro al confirmar. Anotar el instante en que se ve el marco, el instante en que aparece la primera letra escrita y si responde al menú **Archivo**. Si tarda, comprobar si Terminal sigue respondiendo y tomar una muestra a los 60 segundos y otra a los 180 con `winelog sample espera60` y `winelog sample espera180`. Si completa el arranque, tomar `winelog sample responde`. Registrar si hubo mensajes del controlador, si el escritorio nativo siguió respondiendo y si había swap.

Para terminar la primera captura del Acer, ejecutar

```text
winelog status
winelog save /ACER01.TXT
savecom1 /ACERBOOT.TXT
perfmon off
```

Repetir después de cerrar Notepad normalmente, con `/ACER02.TXT` y las mismas muestras. Si el arranque de Wine agota el plazo, exportar igual mientras Terminal siga utilizable. Cada exportación de `winelog` requiere un nombre nuevo. Si el medio responde a lecturas pero la exportación falla, probar otra unidad montada con escritura. Si el sistema entero se congela, los datos de RAM se pierden al reiniciar. Para una repetición con cable serie, usar `winelog start` sin `quiet` y guardar la salida en el otro equipo. El modo `quiet` evita transmitir el registro carácter por carácter durante la medición.

Apagar normalmente y extraer los TXT con el [lector BFS4 para Windows](../../tools/bfs4_windows/README.md). Adjuntar ambos TXT, modelo, RAM, medio, tiempos observados y cualquier mensaje visible. El diagnóstico del Dell y el HP usa el mismo procedimiento con nombres propios.

## Qué mide la captura

`WDIAG:CPU` mide ticks de CPU ocupada del sistema, cambios de contexto, IRQ y tiempo de presentación. `WDIAG:IO` mide solicitudes completadas, sectores, media, máximo y errores por tipo de dispositivo. ATA es 1, ATAPI es 3, USB es 4 y AHCI es 6. Los tiempos son inclusivos desde la entrada a la capa de bloque y pueden contener espera de candado, desplanificación y trabajo del controlador. El volumen se obtiene de los sectores de la unidad. `WDIAG:PAGER` mide materializaciones, expulsiones, fallos y aciertos o fallos al resolver la caché de origen de una página de archivo. No cuenta accesos que ya resuelve el hardware mediante una PTE presente. `WDIAG:SWAP` mide slots y transferencias. Los contadores de memoria y swap son acumulados desde el arranque. Si el paginador o swap ya tienen el candado tomado, la captura devuelve `busy` y permite reintentar.

`WDIAG:SERVER` registra ticks de CPU y tiempos inclusivos de operaciones de bloque y esperas en IPC local completadas por `wineserver`. También registra el tiempo acumulado del sistema para adquirir el candado de bloque. Una espera en curso aparecerá en el contador al regresar. `WINE:TIME` incluye TinyX, prefijo, tema, creación del proceso y primer marco. La primera letra observada es una comprobación de respuesta independiente. `perfmon now` ofrece perfiles de CPU y tareas por intervalo y reinicia ese intervalo. El tiempo exclusivo fuera de CPU dentro de cada controlador y el coste individual de las invalidaciones de TLB siguen pendientes de instrumentación específica.

## Aislamiento y pruebas

El control reciente usa Wine 11 Full PIC con prefijo preparado, Pentium III, TCG, una vCPU, 192 MiB, IDE y snapshot. Los cinco controles anteriores tuvieron medianas de 24,33 s al primer marco y 25,85 s al primer glifo. Se reproduce con el runner de Wine y el mismo kernel e imagen congelados. Las opciones `--disk-read-bps` e `--disk-read-iops` limitan por separado el caudal y la tasa de solicitudes QEMU. `--disk-limit-after-desktop` conserva el overlay por defecto y aplica los límites cuando Vision libera el escritorio. `--disk-cache none` usa I/O directa del anfitrión para el archivo de la copia desechable. `--disk-read-delay-ms 0` sirve la copia mediante nbdkit sin demora. Un valor mayor añade una demora fija por lectura NBD desde el arranque. Las cachés de BlesKernOS, del controlador y del dispositivo conservan sus políticas. [QEMU](https://www.qemu.org/docs/master/system/invocation.html) · [nbdkit](https://libguestfs.org/nbdkit-delay-filter.1.html)

En el control IDE sin caché de archivo del anfitrión, Wine alcanzó la creación del proceso y no mostró el marco en los 462 s transcurridos desde que el arnés observó el lanzamiento. ATA registró un fallo DMA de escritura y regresó a PIO. QMP midió 23.853 lecturas, 14.044 escrituras y 3.268 vaciados en ese tramo, con una suma de 150,17 s de servicio para lecturas. El control NBD con demora cero llegó al proceso objetivo y también registró fallos en la ruta de escritura ATA y en la creación de archivos temporarios de registro y fontconfig. Las diferencias de backend, la transición a PIO y el trabajo de fondo impiden atribuir esos tiempos exclusivamente a la latencia de lectura.

| Prueba emulada | Resultado |
| --- | --- |
| IDE sin caché de archivo anfitrión y límite 1 MiB/s | Venció el plazo sin marco. El lanzamiento avanzó al proceso objetivo. |
| IDE con NBD y 4 ms por lectura | Venció el plazo antes de lanzar Wine, durante la inicialización de Vision. |
| IDE con snapshot y límite de 125 IOPS aplicado al cargar el escritorio | 47,00 s al marco y 49,07 s al glifo. Teclado, portapapeles y salida 0. |
| IDE con snapshot y límite de 1 MiB/s aplicado al cargar el escritorio | 100,33 s al marco y 105,45 s al glifo. Teclado, portapapeles y salida 0. |
| IDE con copia RAW en tmpfs del anfitrión | 30,05 s al marco y 31,63 s al glifo. Teclado, portapapeles y salida 0. El invitado siguió usando ATA y BFS4. |
| IDE con los cambios de BFS4, snapshot | 34,13 s al marco y 37,56 s al glifo. Teclado, portapapeles y salida 0. |
| IDE con R5, snapshot | 36,34 s al marco y 38,57 s al glifo. Teclado, portapapeles y salida 0. |

Una prueba anterior con UHCI completó teclado, portapapeles y cierre después de crear el marco a los 390,25 s del invitado. En otra muestra detenida a 240 s se encontró wineserver en la espera de avance de trama UHCI. Allí hay esperas de envío y retiro de TD distintas. Se conservan las dos tramas de retiro y las comprobaciones de propiedad del controlador. En el control IDE con caché el volumen de E/S era mayoritariamente de lectura por bytes, pero hubo 1.372 escrituras y 1.372 vaciados hasta el marco en una corrida de referencia. Estos síntomas hacen necesario medir tanto el camino ATA y USB como los vaciados síncronos de BFS4. [Informe anterior](../WINE-PERFORMANCE-REPORT.md) · [Control IDE](WINE-ANTIX-BASELINE-2026-12-03.md)

La corrida funcional UHCI de R5 agotó su plazo sin marco. A los 380,51 s desde el lanzamiento observado, el PC de la vCPU estaba en `uhci_wait_frame_advance`. El stack de wineserver contenía `usb_msc_command`, `usb_block_write`, `bfs4_journal_publish` y `bfs4_journal_finish`. El PID de wineserver era dueño de los candados de bloque y VFS y había 30 tareas esperando VFS. QMP registró 9.944 escrituras y 9.824 vaciados, con menos de 3 s sumados de servicio de lectura y escritura del backend. La captura ubica una demora en la confirmación de metadatos por UHCI en el invitado. Para atribuir la duración total hacen falta más muestras y el registro del Acer.

BFS4 conservaba el prefijo de bloques recién copiado, pero volvía a incluirlo en la siguiente solicitud al dispositivo. El caso controlado con 4 KiB calientes y 4 KiB fríos pasó de una lectura de 8 KiB a una lectura de 4 KiB. La prueba verificó el contenido en ambos perfiles de memoria. Se integró también la publicación del primer lote de undo del diario ya ensayada en RDC. Con una cabecera previa válida evita la escritura durable de la cabecera activa vacía. Los registros quedan durables antes de activar la cabecera y de modificar los sectores de destino. El camino previo cubre medios con un diario inicialmente a cero o una secuencia que volvió a cero. El ensayo focal pasó de cinco a cuatro escrituras en `chmod` y conservó el orden de recuperación. Una ronda previa UHCI registró 32/32 sectores correctos, 470 → 417 ticks y 233 → 198 escrituras y vaciados, una muestra por variante. Esa ronda corresponde al candidato anterior documentado, no a una medición física de esta imagen. [Pruebas anteriores del diario](RDC-OPTIMIZATION-2026-12.md)

`file_drop` elimina marcos limpios al cerrar la última referencia, además de liberar el objeto de archivo. Una reapertura anterior había liberado 4.605 páginas. La retención futura necesita reacondicionar la identidad e invalidación ante escritura, truncado, desvinculación y reutilización del inodo. Se mantiene la política previa mientras se mide con el nuevo contador. El clonador del paginador comparte orígenes limpios pero puede copiar marcos privados y hacer lecturas de swap para el hijo. Esas copias, la calibración de TSC contra PIT y la diferencia entre marco y píxeles publicados se miden por separado de la fase de almacenamiento. [Auditoría arquitectónica](WINE-ANTIX-BASELINE-2026-12-03.md)

El benchmark `tests/kernel/run_usb_perf.py --vm-perf` usa un ELF Linux i386 sin Wine. Mapea 1 MiB, toca 256 páginas de archivo en orden pseudoaleatorio y repite el mapeo tres veces. Luego comprueba 256 primeras escrituras anónimas y 32 ciclos `fork`/`waitpid` con escritura aislada en el hijo. A 192 MiB, el primer toque del archivo tardó 120 ms por IDE y 12.970 ms por UHCI. Los tres remapeos costaron 20–30 ms por IDE y 10–20 ms por UHCI. Las 32 creaciones y esperas tardaron 1.040 ms por IDE y 640 ms por UHCI en una muestra de cada caso. El descenso al repetir el mapeo mide cachés calientes del invitado y del anfitrión. Los tiempos de `mmap` cayeron en uno o ningún tick del reloj de 100 Hz. El modo ordinario del runner conserva los bancos independientes de lectura secuencial y aleatoria.

La repetición de escrituras nativas UHCI con los kernels locales verificó los 32 sectores en ambos casos. El tiempo fue 5,53 → 3,87 s y QMP observó 233 → 161 vaciados. Es una pareja de muestras con actividad de fondo. El ensayo con cortes cubrió 153 límites de solicitud, 748 límites de sector y 68 errores de renombrado tras persistencia. La imagen USB R2 llegó al escritorio con su hash intacto. La exportación silenciosa se comprobó por IDE y UHCI con una copia de diagnóstico y una comprobación del diario tras el apagado.

R5 conserva el plazo ATA de cinco segundos con PIT activo y aplica el tope de sondeos mientras el reloj no avanza. Antes, la ruta de DMA agotó los sondeos a los 76 ticks, con 100 Hz. Se observó `BM=0x04` después de detener el controlador y una espera distinta de `CACHE FLUSH` con `BSY` todavía activo. El nuevo registro distingue el estado observado antes y después de detener el bus master. Las pruebas simuladas verifican una transferencia que completa después del tope anterior, el vencimiento de cinco segundos, el resguardo con PIT inmóvil, la integridad del buffer y la política de vaciado. Con I/O directa R5 también registró un fallo de `CACHE FLUSH`, pasó a PIO y agotó el plazo antes del marco. Ese fallo sigue abierto y es prioritario en la comparación física. [Intel PIIX/PIIX3](https://bitsavers.trailing-edge.com/components/intel/pci/290550-001_82371FB_82371SB_PCI_ISA_IDE_Xcelerator_199605.pdf)

La imagen USB R5 exacta llegó al escritorio por UHCI y el hash permaneció intacto. En una copia IDE de R5 con archivo de disco respaldado por RAM, se exportó una muestra después de crear el proceso de Wine. En ese punto, el registro mostró 146 ticks de CPU de wineserver, 299 operaciones de bloque que sumaban 91 ms y 1.049 esperas IPC que sumaban 2.479 ms. La unidad de origen y el perfil de E/S se conservan en la evidencia.

En el control IDE configurado a 128 MiB, el lanzador de prueba creó el proceso, `/OPT/WINE/bin/wine` devolvió `Exec format error` y el objetivo terminó con código 127. La guarda de memoria sigue activa en la configuración estándar. En ese mismo tamaño de RAM, el benchmark nativo leyó correctamente 256 KiB en lecturas secuenciales de 1 KiB y otros 256 KiB en orden aleatorio, en 5 y 19 ticks a 100 Hz, respectivamente.

El kernel experimental con `WINE_LOW_RAM_EXPERIMENT=1 WINE_PAGER_COMPACT=1` completó Notepad por IDE a 128 MiB. Registró 43,59 s al marco y 46,85 s al glifo, con teclado, portapapeles y salida 0. La imagen USB experimental arrancó hasta el escritorio en QEMU UHCI. En un ensayo IDE a 192 MiB, R5 completó dos aperturas con servidor cerrado entre ciclos. El primer marco fue 50,62 s al abrir y 41,29 s al reabrir. El control previo medido con otro kernel había mostrado una reapertura más lenta que la primera apertura. Cada par mide el efecto conjunto del estado del invitado y sus cachés, incluido el contenido preparado durante el primer ciclo.

El TravelMate 250 documentado utiliza ICH4-M. El controlador PATA `8086:24ca` faltaba de la selección DMA y la combinación quedaba por la ruta PIO. R6 conserva los requisitos de modo de compatibilidad, BAR de E/S válido, bus mastering anunciado y una unidad con UDMA2. La prueba simulada validó la programación de UDMA2, el rechazo en modo nativo o sin capacidad de bus mastering y la restauración de los registros previos si falla el comando al disco. El USB exacto de R6 llegó al escritorio en QEMU UHCI. El identificador del Acer, la activación de UDMA2 y la mejora real se comprueban con el par físico. [Ficha Intel ICH4-M](https://www.intel.com.tw/content/dam/doc/datasheet/82801dbm-i-o-controller-hub-4-mobile-datasheet.pdf) · [Selección ICH4 en Linux](https://github.com/torvalds/linux/blob/master/drivers/ata/ata_piix.c) · [Perfil del TravelMate 250](../platform/travelmate250.md)

Para recuperar evidencia local, las corridas de WSL están en `~/bk-wine-physical-20261203/`. Los resultados resumidos están en `build/wine-physical-20261203/evidence/` y los resultados de arranque del medio exacto en `build/wine-physical-20261203/usb-boot-r5/`.

Para repetir la comparación desde WSL, ejecutar desde el repositorio con la misma copia Full PIC y los binarios congelados.

```sh
base="$HOME/bk-wine-speed-20261202/fullpic.img"
frozen="$HOME/bk-wine-antix-comparison/bk"
kernel=build/wine-physical-20261203/kernel-r5
python3 tests/kernel/run_wine_gui_smoke.py --base "$base" \
  --kernel-dir "$frozen/frozen-openat" --vision "$frozen/frozen/vision.o" \
  --out "$HOME/wine-125-iops-rerun" --ram 192 --smp 1 --accel tcg \
  --no-cpu-debug --wine-debug=-all --lifecycle --cycles 1 --interactive-timing \
  --io-timeline --disk-limit-after-desktop --disk-read-iops 125 --timeout 180
python3 tests/kernel/run_usb_perf.py --base "$base" --payload "$kernel" \
  --out "$HOME/wine-vmperf-usb-rerun" --ram 192 --disk-bus usb --vm-perf
```

Para probar lecturas nativas en lugar del ELF de memoria, omitir `--vm-perf`. Para el control de memoria sobre IDE, usar `--disk-bus ide` y un directorio de salida nuevo. Para aislar el volumen sin overlay se puede elegir `--disk-cache writeback` y situar `--out` en un tmpfs del anfitrión. BlesKernOS continúa usando su controlador y el sistema de archivos del invitado en esa prueba.
