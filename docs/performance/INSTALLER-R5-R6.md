# Instalador de BlesKernOS 0.10

## Revisión de fuentes y red local

La revisión usa Arimo para el texto y Helvetica Bold Bitmap para los títulos. Los dos archivos BFN de `assets/fonts` se copian durante el arranque del instalador para que el asistente pueda usarlos desde la bienvenida.

La página Red local permite elegir el grupo de trabajo, anunciar el equipo y publicar `/DOCUMENTS/COMPARTIR` con un nombre de recurso editable. Compartir requiere marcar la opción de invitados. El acceso es de solo lectura hasta marcar **Permitir escritura**. El servicio nativo de archivos de BlesKernOS carga la configuración al arrancar. El botón **TCP/IP…** abre DHCP e IPv4 manual. El flujo pasa de Red local al resumen y deja la selección del modo gráfico al sistema.

Las mediciones y capturas de las secciones siguientes corresponden a la entrega anterior. Para verificar la revisión, usar `--workgroup taller --share read` o `--share write` con `tests/installer/run_wizard.py`. El verificador comprueba el grupo anunciado, la configuración de inicio de LAN Files y los permisos guardados.

## Referencia y cambios medidos

La imagen histórica copiaba los BKL3 desde el CD al disco y volvía a leerlos durante el primer arranque. El ensayo de referencia usó QEMU TCG, Pentium III, un procesador, 256 MiB y una imagen BFS4 descartable de 1536 MiB. El instalador leyó un árbol inicial de 625.249.967 bytes. La estimación de espacio fue de unos 1226 MiB.

Durante la copia de la referencia se registraron 75 s en lecturas del CD y 1593 s en operaciones sobre el disco invitado. La muestra corresponde a un punto intermedio de la copia de `WINE.BKL`. El ensayo histórico quedó limitado por el plazo del banco de pruebas y no produjo un tiempo completo.

El primer piloto por CD completó la etapa inicial en 165,263 s desde el inicio de QEMU. El piloto con el asistente, que incluyó instrumentación y cambios en el kernel, completó la misma etapa en 299,907 s. El segundo piloto registró un retorno a PIO después de un fallo de vaciado DMA en el controlador emulado. Los pilotos tienen cargas y estados de E/S distintos. Sus tiempos sirven para reproducir el proceso y localizar el costo por fase.

El cambio de medio deja los BKL3 en el CD, valida la identidad del conjunto y extrae cada paquete seleccionado mediante el mismo formato, CRC32 y reglas de publicación. El disco conserva los archivos mínimos de arranque, las preferencias pendientes y los metadatos que vinculan el CD. Se conserva la ruta de los medios anteriores que traen sus paquetes dentro del bootstrap.

Los bloques de escritura de extracción pasan de 32 a 128 KiB y la lectura anticipada de 32 a 64 KiB. Se mantienen los archivos temporales de extracción, sus comprobaciones, el umbral de escritura directa de 32 KiB y los checkpoints de BFS4. Los búferes se reservan durante la extracción y existe una reserva reducida de 32 KiB por dirección. `[SETUP:BKL3:STAGES]` registra lecturas y escrituras en ticks del PIT. La diferencia entre el tiempo total y el tiempo de E/S engloba trabajo de decodificación y CRC, directorios, confirmaciones de metadatos y esperas del planificador. El banco registra además el tiempo de CPU del proceso QEMU durante la extracción.

ATAPI mantiene su ruta PIO, con lecturas de hasta 32 sectores por orden cuando la unidad las acepta y retorno a lecturas de un sector. El cambio ICH4-M afecta la ruta ATA del disco de destino. El prefijo y el servidor de Wine se preparan bajo demanda al usar el entorno de compatibilidad.

## Controles

- La primera etapa selecciona disco y partición, mide la capacidad y exige confirmación explícita de formato. El asistente muestra el destino registrado.
- Mínima incluye la base y el escritorio. Típica suma aplicaciones y recursos. Completa agrega Wine si el catálogo del medio lo incluye. Personalizada permite seleccionar paquetes opcionales y cuantifica los bytes extraídos. La comprobación inicial conserva un margen para todos los paquetes del medio.
- El asistente guarda usuario y nombre del equipo en el perfil único del sistema. Usa el nombre del equipo también como identidad de descubrimiento LAN.
- La página regional guarda idioma, teclado US o ES, formato y zona horaria. El ajuste expreso del reloj valida fecha y hora y actualiza el RTC durante la finalización. El reloj analógico permite elegir los minutos.
- La página de red muestra el adaptador activo y guarda DHCP o IPv4 manual con segundo DNS, visibilidad y arranque de LAN Discovery. Estos ajustes se aplican en el siguiente arranque.
- El selector gráfico enumera modos del controlador activo. El arranque puede conservar su modo automático o aplicar un modo anunciado por ese controlador. Vision carga el fondo inicial elegido. La selección del controlador y las decisiones de aceleración quedan a cargo de la detección del sistema.
- El progreso muestra componente, archivo, bytes leídos, velocidad media y estimación cuando hay suficientes muestras. Cancelar antes de la extracción apaga el equipo conservando el bootstrap. Un error de medio permite reintentar.

## Construcción y pruebas

Desde la raíz del repositorio en Linux o WSL:

```sh
bash tools/build_installer_ab.sh IMAGE_BFS4 NUEVO_DIRECTORIO WINE_LAUNCH_ELF
python3 tests/installer/test_firstboot_bootstrap.py
python3 tests/installer/test_bkl_stream_buffer.py
python3 tests/installer/test_installer_safety.py
python3 tests/installer/test_installer_checkpoint.py
python3 tests/installer/run_cd_bootstrap_install.py --iso BlesKernOS-0.10-R5.iso --out bootstrap-r5
python3 tests/installer/run_wizard.py --disk bootstrap-r5/fresh-disk.img --iso BlesKernOS-0.10-R5.iso \
    --out wizard-r5 --profile complete --network static --adjust-clock --workgroup taller --share read
python3 tests/installer/verify_wizard_disk.py wizard-r5/result.json
```

Repetir con R6 y un disco nuevo. El constructor guarda los hashes de entrada, las diferencias de archivos, la descripción de El Torito y los hashes SHA-256 de ambas ISO. Incluye el lanzador de diagnóstico de Wine en su paquete y las lecturas comprobadas `USBPERF.BEX` en el paquete de aplicaciones. La carpeta `DIAG` del CD contiene el informe anterior de diagnóstico.

## Comparación controlada de la copia inicial

El control de copia local se generó con los mismos cuatro BKL3 y el mismo kernel R5 que su piloto por CD. Se reubicaron los archivos en `INSTALL/BOOTSTRAP/SYSTEM/SETUP` y se ajustó el puntero del medio. Se usó un disco descartable por corrida y respaldo de disco en `tmpfs` de WSL con el caché normal de QEMU.

| Carga | Bytes copiados antes del primer reinicio | Copia inicial medida en el invitado |
| --- | ---: | ---: |
| Control con paquetes residentes | 624.373.104 | 104,82 s |
| Referencia R5 con paquetes en CD | 1.366.877 | 2,21 s |
| Candidato R6 con paquetes en CD | 1.366.877 | 2,30 s |

Los cuatro paquetes suman 623.006.344 bytes comprimidos. El cambio elimina esa escritura temporal y su lectura posterior desde BFS4. En las corridas del piloto, el control consumió 177,14 s de extracción en el invitado. R5 por CD consumió 288,09 s y R6 por CD 284,67 s con ejecuciones simultáneas. La extracción local fue más rápida en esa muestra y la copia inicial adicional compensó gran parte de esa diferencia. La variación de carga y la unidad óptica emulada limitan la inferencia de mejora total.

## Validación de las imágenes entregadas

Las ISO de entrega están en `build/installer-r56/release` junto a `SHA256SUMS`, `capturas` y `pruebas`. Los manifiestos extraídos difieren en `BOOT.IMG`, `INSTALL/KERNEL.BIN` e `INSTALL/STAGE2.BIN`. La imagen de arranque incluye los dos binarios y Stage 2 incorpora la suma del kernel. La compilación de R6 activa la condición de DMA `8086:24ca`.

| Caso TCG | RAM | Copia inicial en invitado | Extracción y finalización de escritorio¹ | CPU de QEMU² | BFS4 tras apagar |
| --- | ---: | ---: | ---: | ---: | ---: |
| R5 Completa | 128 MiB | 2,19 s | 265,19 s | 284,04 s | Limpio, 5576 entradas |
| R6 Completa | 128 MiB | 2,20 s | 265,55 s | 283,91 s | Limpio, 5576 entradas |
| R5 Mínima a 640×480³ | 64 MiB | — | 45,28 s | 47,80 s | Limpio, 597 entradas |
| R5 Típica | 128 MiB | — | 72,24 s | 75,38 s | Limpio, 925 entradas |
| R5 Personalizada, solo base y recursos | 128 MiB | — | 56,95 s | 58,91 s | Limpio, 638 entradas |

¹ Tiempo del anfitrión desde que comienza la extracción hasta que el asistente termina. ² Suma de CPU de los hilos del proceso QEMU durante ese intervalo. ³ La prueba de 640×480 usa un Stage 2 con esa resolución en una copia descartable del disco. Las corridas usaron un único Pentium III virtual por invitado y respaldo `tmpfs` para los discos. Varias pruebas se ejecutaron simultáneamente.

R5 y R6 iniciaron el escritorio instalado, restauraron IPv4 `10.0.2.42` y emitieron una consulta UDP de descubrimiento con el nombre `BLES-PC`. QMP leyó el RTC después de reiniciar y conservó el ajuste al 14 de marzo de 2027 a las 15:15 UTC, las 12:15 de la zona elegida. Ambas instalaron el teclado español, aplicaron 640×480 a 8 bits y cargaron el fondo elegido. La verificación del disco confirmó la presencia de los componentes, los permisos ejecutables de Wine y la eliminación de los archivos temporales.

Típica y Personalizada iniciaron con DHCP y emitieron consultas de descubrimiento. Mínima arrancó a 640×480 con 64 MiB y respetó la red desactivada. El ensayo de cancelación y el de CD ausente apagaron en forma controlada y conservaron el bootstrap listo para continuar. El diagnóstico de almacenamiento incluido pasó dos lecturas de 1 MiB con hash esperado y las pruebas secuencial y aleatoria de 256 KiB.

Los commits de implementación incluyen `006b1936` para RTC, `32951461` para el flujo CD y BFS4, `009a34d2` para el par IDE, `262c021f` para el asistente y `a2720fd6` para las pruebas de persistencia y el diagnóstico independiente.

## Alcance del medio de esta revisión

El catálogo ofrece un solo perfil de Wine, Full PIC. El asistente también puede instalar los componentes nativos sin Wine. La fase de disco conserva el margen exigido por la carga completa para que las cuatro elecciones sigan disponibles en el primer arranque.

El escritorio de Mínima puede mostrar accesos heredados de aplicaciones opcionales, como NetSurf. La pantalla VGA de preparación del disco muestra el rótulo histórico BlesKernOS Setup 1.0. El nuevo asistente usa la versión 0.10.

Las pruebas en QEMU usan el controlador IDE emulado. La comprobación de ICH4-M y del rendimiento físico requiere acceso al TravelMate 250, Latitude C600 y Compaq nc6400 y un disco de pruebas dedicado.
