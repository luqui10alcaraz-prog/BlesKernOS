# Medios candidatos y validación física pendiente

## Core PIC y Classic PIC de la reanudación

Las copias experimentales están en
`build/wine-classic/resume-reclaim-ab/media/{core,classic}`. El ATA y el
USB de cada perfil pasaron la comprobación BFS4 y tienen el mismo
inventario Wine, incluidos los hashes del prefijo preinicializado.
En QEMU TCG Pentium III, Core llegó al escritorio por ATA y USB UHCI
a 160 MiB y Classic lo hizo a 256 MiB. Se verificó el SHA-256 de cada
medio antes y después del arranque con overlay descartable.

| Perfil | Bytes lógicos de la instalación Wine | Reducción frente a Full |
|---|---:|---:|
| Full de referencia | 440.140.045 | — |
| Classic PIC | 347.492.707 | 21,05 % |
| Core PIC | 329.325.359 | 25,18 % |

[Manifiesto Core PIC](evidence/resume-2026-11-29/media/core/artifacts.json)
[Manifiesto Classic PIC](evidence/resume-2026-11-29/media/classic/artifacts.json)
[SHA-256 de Full](evidence/resume-2026-11-29/full-reference.sha256).

Cada perfil tiene un `install.iso` en la misma carpeta. Ambos CDs
pasaron El Torito, el arranque sin disco duro en QEMU y el CRC de los
cuatro BKL3. Los hashes de los 2.954 archivos Wine de Core y los 2.994
de Classic coinciden con el inventario de origen.
[ISO Core](evidence/resume-2026-11-29/media/core/iso-check-r2/result.json)
[ISO Classic](evidence/resume-2026-11-29/media/classic/iso-check-r2/result.json).

La instalación de Classic PIC desde ese CD terminó en un ATA vacío
de 1.536 MiB y conservó los 2.994 hashes del manifiesto Wine. La VM
usó caché de escritura `unsafe` exclusivamente en el disco descartable
para avanzar el ensayo. El primer arranque de Notepad a 256 MiB desde
el ATA instalado encontró el fallo intermitente de creación de ventana.
Una copia del mismo ATA completó teclado, portapapeles y salida 0 con
la traza de Wine activada.
[Instalación Classic](evidence/resume-2026-11-29/media/classic/fresh-install-cached/result.json)
[Fallo inicial](evidence/resume-2026-11-29/256-classic-pic-cd-installed-r1/failure.json)
[Repetición](evidence/resume-2026-11-29/256-classic-pic-cd-installed-trace/result.json).

La revisión `build/wine-classic/resume-reclaim-ab/media-r2/{core,classic}`
incluye las ranuras de señales y la comprobación FBO de WineD3D. Los ATA y
USB de ambos perfiles llegaron al escritorio a las mismas cantidades de
RAM, con el inventario Wine idéntico entre buses. Los cuatro SHA-256
coincidieron con un segundo empaquetado a partir de los mismos insumos.
Desde el ATA Core de esta revisión, Notepad pasó dos ciclos a 160 MiB.
[Manifiesto Core r2](evidence/resume-2026-11-29/media-r2/core/artifacts.json)
[Manifiesto Classic r2](evidence/resume-2026-11-29/media-r2/classic/artifacts.json)
[Repetición de hashes](evidence/resume-2026-11-29/media-r2/reproducibility.json)
[Core r2 a 160 MiB](evidence/resume-2026-11-29/160-core-pic-media-r2-r1/result.json).

Los CDs r2 están en `media-r2/{core,classic}/iso-validated/install.iso`
dentro del mismo directorio de trabajo. Incluyen los binarios de arranque
identificados por los manifiestos ATA y USB r2. Se verificaron El Torito,
el arranque sin disco, los cuatro BKL3 y los hashes del inventario Wine.
En la primera tanda, el CD Core agotó el plazo de la extracción tras
pasar de DMA a PIO. El CD Core r2 completó una instalación nueva en ATA
y conservó los 2.954 hashes de Wine. El CD Classic r2 completó el
mismo recorrido y conservó los 2.994 hashes. Se utilizó la caché
de escritura de QEMU solo en los discos descartables.
[ISO Core r2](evidence/resume-2026-11-29/media-r2/core/iso-validated/iso-check-r2/result.json)
[ISO Classic r2](evidence/resume-2026-11-29/media-r2/classic/iso-validated/iso-check-r2/result.json)
[Ensayo que pasó a PIO](evidence/resume-2026-11-29/media/core/fresh-install-cached/serial-observations.log)
[Instalación Core r2](evidence/resume-2026-11-29/media-r2/core/iso-validated/fresh-install-cached/result.json)
[Instalación Classic r2](evidence/resume-2026-11-29/media-r2/classic/iso-validated/fresh-install-cached/result.json).

El inventario posterior al CD r2 también detectó 1.739 modos distintos
en Core y 1.779 en Classic. BKL3 transfería los bytes y el instalador
creaba esos archivos con `0644`. El empaquetador CD identifica ahora
los permisos de archivos regulares en la imagen BFS4 y escribe
registros de archivo BKL3 tipo 3 para los modos que difieren de
`0644`. El instalador valida los bits `0777` y aplica el modo al
publicar archivos nuevos verificados o, para reemplazos, dentro del
archivo temporal antes de renombrarlo. Los registros legados conservan
su formato y siguen siendo legibles. El empaquetador de disquetes
continúa escribiendo registros legados.
[Comparación de modos](evidence/resume-2026-11-29/media-r2/installed-mode-comparison.json)
[Regresiones del instalador](evidence/resume-2026-11-29/installer-mode-host-regressions.log).

Los CD con ese registro están en `media-r2/{core,classic}/iso-posix/install.iso`.
Ambos pasaron El Torito, el arranque sin disco y la comparación de
modos y hashes de Wine con el ATA de origen. El disco instalado desde
el CD Core conservó también los 2.954 hashes y modos, con cero
diferencias, en una auditoría independiente desde Windows. Notepad
mostró su primera ventana a 160 MiB desde una copia de ese ATA.
Classic también conservó los 2.994 hashes y modos en un disco
virtual en memoria. El resultado se reprodujo al copiar el bootstrap
ya instalado y reanudar el asistente gráfico. Notepad mostró su
primera ventana a 256 MiB desde esa segunda copia. El ensayo con el
disco virtual en almacenamiento normal registró errores y reintentos
ATA y se detuvo después de validar las dos instalaciones en memoria.
[CD Core](evidence/resume-2026-11-29/media-r2/core/iso-posix/iso-check-r2/result.json)
[CD Classic](evidence/resume-2026-11-29/media-r2/classic/iso-posix/iso-check-r2/result.json)
[ATA instalado Core](evidence/resume-2026-11-29/media-r2/core/iso-posix/fresh-install-cached/mode-audit-native.json)
[ATA instalado Classic](evidence/resume-2026-11-29/media-r2/classic/iso-posix/fresh-install-cached-ramdisk/result.json)
[Instalación Classic reanudada](evidence/resume-2026-11-29/media-r2/classic/iso-posix/fresh-install-cached-ramdisk-resumed/result.json)
[Ventana desde el ATA Core](evidence/resume-2026-11-29/core-pic-cd-file-modes-prebuilt/result.json)
[Ventana desde el ATA Classic](evidence/resume-2026-11-29/classic-pic-cd-file-modes-prebuilt/result.json).

Para repetir el empaquetado, usar una carpeta de salida nueva, la
imagen ATA del perfil y los `kernel.bin` y `stage2.bin` verificados del
directorio `kernel-cd-file-modes`. Las opciones `-o` fijan los binarios
de arranque que incluyen el lector del registro nuevo. Para reproducir
el CD histórico `iso-validated` con el kernel anterior, usar
`kernel-delivery-r2` y añadir `ISO_PRESERVE_MODES=0`. El árbol ISO de
salida se borra al empezar.

```sh
set -e
work=build/wine-classic/resume-reclaim-ab
profile=core
kernel_dir=$work/kernel-cd-file-modes
output=$work/media-r2/$profile/iso-rebuild
mkdir "$output"
make -o "$kernel_dir/kernel.bin" -o "$kernel_dir/stage2.bin" iso \
  KERNEL_BIN="$kernel_dir/kernel.bin" BOOT2_BIN="$kernel_dir/stage2.bin" \
  ISO_PAYLOAD_IMG="$work/media-r2/$profile/ata.img" ISO_ROOT="$output/iso-tree" \
  ISO_BOOT_IMG="$output/cdboot.img" ISO_IMAGE="$output/install.iso"
```

Un ciclo de Notepad a 160 MiB desde una copia de diagnóstico USB
UHCI pasó teclado, portapapeles, descarte y cierre normal. La caché
BFS4 bajó de 2.048 a 1.024 entradas bajo presión real del heap. La
primera superficie tardó 364,49 s del reloj del launcher en esta
ejecución. PlugPlay agotó su plazo de autoarranque durante la prueba.
[Ciclo USB Core](evidence/resume-2026-11-29/160-core-pic-usb-r1/result.json).

Los manifiestos identifican el kernel de medios con heap equilibrado
y caché BFS4 recuperable por presión. Para volver a Full, arrancar una
copia de `build/bleskernos-ata-user.img` y conservar antes los datos de
la copia de prueba. En hardware físico, usar los medios en una máquina
de prueba y comprobar primero disco, modo de vídeo, teclado, ratón y
arranque nativo. Sigue pendiente probarlos en la Dell Latitude C600 y
la Acer TravelMate 250.

Los medios v2 para Classic y Core están en
`build/wine-classic/media-v2/{classic,core}`, con `test.img` para ATA y
`usb.img` para USB. Incluyen el kernel con recolección periódica y el
agrupador de descriptores del paginador. Se validó la pareja stage2/kernel
antes de escribir el área de arranque y se comprobó BFS4 en los medios
resultantes. El inventario Wine de cada USB coincide archivo por archivo
con v1. En ATA se comparó toda la partición BFS4 desde el sector 4096 y
su hash también coincide con v1 para cada perfil.
[Hashes e inventario v2](evidence/runtime-media-v2.json).

`make wine-profile-classic WINE_PROFILE_KERNEL_DIR=<directorio>` y
`make wine-profile-core WINE_PROFILE_KERNEL_DIR=<directorio>` pueden
incorporar una pareja compilada de `kernel.bin` y `stage2.bin` a una nueva
imagen candidata. Si se omite la variable, conservan el área de arranque
de la imagen fuente. Classic USB v2 llegó al escritorio y a reposo en
QEMU TCG Pentium III, 256 MiB, UHCI. El escritorio apareció a 137,328 s y
reposo a 144,375 s de host. Es un único arranque observado, con el hash
del medio conservado. Core USB v2 y el arranque físico siguen pendientes.
[Resultado Classic USB v2](evidence/classic-usb-v2-uhci/result.json).

Las imágenes v1 con selección de DLL están en
`build/wine-classic/image-{classic,core}-runtime-v1`. Cada carpeta contiene
`test.img` para ATA y `usb.img` para USB. Ambas USB pasaron la inspección
BFS4 en LBA 6144. Sus hashes SHA-256 son:

| Perfil USB v1 | SHA-256 |
|---|---|
| Classic | `375246f98689dad1b4ec6b3e1bea7a4694d0ec836c638cc8acfd9177559d19f4` |
| Core | `e535e114b1532d2368f31e944693b33146a9c891094e74689a5ac214885a3694` |

La prueba UHCI de abajo corresponde a la ronda anterior. El arranque USB v1
y las pruebas físicas de Dell C600 y TravelMate siguen pendientes.
El inventario de cada USB v1 coincide por archivo con la selección del ATA,
incluida la identidad de los archivos retenidos del disco Full.
[Comparación v1](evidence/runtime-media-v1.json).

El hardware físico prioritario es Dell Latitude C600; después Acer TravelMate
250. No se ha ejecutado esta serie en ninguno. Se conserva un único runtime y
los drivers del disco original, con selección por hardware; no se mantienen
dos forks ni se fuerza VirGL en equipos que carezcan de ese backend.

Artefactos generados:

| Medio | Ruta | Estado |
|---|---|---|
| Full de referencia | `build/bleskernos-ata-user.img` | Conservado, hash de BASELINE.md |
| Classic candidato ATA | `build/wine-classic/image-classic/test.img` | BFS4 limpio, runtime retenido idéntico; Notepad TCG 256 MiB pasa teclado/portapapeles/reinicio Vision |
| Classic candidato USB/MBR | `build/wine-classic/image-classic/classic-usb.img` | 806354944 bytes, partición LBA 2048, BFS4 en LBA 6144; inventario limpio; segunda prueba UHCI TCG llegó a IDLE en 39,047 s; primera agotó 90 s |

SHA-256 USB:
`ad6abcab371656719370f6c41cf627e947160290ddc80fe18da63611910e8ed8`.
La conversión se hizo con `tools/build_usb_image.py`, `build/mbr.bin` y ATA
candidato; ajusta geometría y checkpoints del journal. El inventario USB
`evidence/installed-classic-usb.json` conserva tamaños y hashes de archivos.
Las imágenes de diagnóstico que contienen monitores no son estos medios.
`evidence/usb-comparison.json` verifica igualdad de archivos ATA/USB;
`classic-usb-uhci-256-extended/result.json` registra el arranque UHCI aprobado,
con escritorio liberado a 34,016 s host. La dispersión respecto al primer
timeout no permite prometer ese tiempo en otra ejecución ni en hardware.

Reproducción del medio, siempre con destino nuevo:

```sh
python tools/build_usb_image.py build/wine-classic/new-classic-usb.img build/wine-classic/image-classic/test.img build/mbr.bin
python ports/wine/scripts/classic-image-audit.py --image build/wine-classic/new-classic-usb.img --boot-sectors 6144 --output build/wine-classic/new-usb-inventory.json
python ports/wine/scripts/classic-boot-baseline.py --image build/wine-classic/new-classic-usb.img --out build/wine-classic/new-usb-boot --ram 256 --disk-bus usb-uhci --seconds 240
```

La primera entrega es un candidato de distribución sin SDK/manuales. Core y
Classic todavía comparten runtime. No cumple aún el objetivo de Word 97/32 MiB
ni Wine Classic/64 MiB: el guard actual bloquea Wine con <=128 MiB físicos.
No cambiar RAM reportada ni saltar ese guard como sustituto de optimización.

Protocolo físico futuro, registrando modelo, RAM, CPU, disco, firmware y GPU:

1. Arranque nativo y captura de log de RAM/driver antes de abrir Wine.
2. Con RAM permitida por política, Notepad: escribir, copiar/pegar, guardar,
   cerrar, reabrir y comprobar contenido. Repetir cierres/aperturas y medir
   RAM física global, swap, CPU y tiempo por fase.
3. Repetir con software/GDI y backend acelerado disponible, verificando píxeles
   y estabilidad. No interpretar la prueba QEMU como prueba ATI/Intel física.
4. Añadir Word 97 y juegos desde medios legales disponibles, con dataset y
   acciones verificables; no extrapolar del probe sintético o del instalador.
5. Ante regresión, conservar logs y repetir la misma operación con Full de
   referencia. No sobrescribir esa imagen ni la instalación de trabajo.

La preparación de un medio y su checksum no certifican instalación física,
compatibilidad de BIOS USB, aceleración ni estabilidad prolongada.
## Candidato Core compilado

El directorio `build/wine-classic/internal-built-core-validated-r1` contiene
el ATA `test.img` y el USB `core-usb.img`. BFS4 está limpio en ambos y el
payload tiene el mismo SHA-256. Se incorporó el kernel de los ensayos de
Notepad que pasaron con prefijo existente a 256 MiB y nuevo a 512 MiB.
Los medios ATA y USB UHCI llegaron al reposo del escritorio con 256 MiB
en QEMU TCG y conservaron su hash. La prueba USB cubre el arranque
nativo. Un ensayo posterior con el fixture Notepad por USB UHCI a 256 MiB
arrancó TinyX y lanzó la aplicación, que salió con código 1 antes de
mostrar una ventana. Full pasó el ciclo por el mismo bus y con el mismo
kernel y fixture. Core completó la repetición con traza de procesos
habilitada y la primera superficie llegó a 182,510 s. Quedan pendientes
medir la estabilidad por USB y las pruebas
físicas en la Dell Latitude C600 y la Acer TravelMate 250.
[Hashes y geometría](evidence/internal-built-core-r1/validated-media.json)
[Arranque ATA](evidence/internal-built-core-ata-boot-r1/result.json)
[Arranque USB UHCI](evidence/internal-built-core-usb-boot-r1/result.json).
[Fallo de Notepad por USB](evidence/internal-built-core-usb-gui-r1/failure.json).
[Control Full por USB](evidence/internal-full-usb-gui-control-r1/result.json).
[Repetición Core por USB](evidence/internal-built-core-usb-gui-r2/result.json).

## Candidato Classic compilado

`build/wine-classic/internal-built-classic-r1` contiene `test.img` para ATA
y `classic-usb.img` para USB. BFS4 está limpio y tiene el mismo SHA-256 de
payload en ambos medios. La prueba de Notepad a 256 MiB usó el ATA y
completó dos ciclos. El USB UHCI llegó al reposo del escritorio en TCG a
256 MiB y conservó su hash. Falta probar Notepad por ese bus y el medio
en hardware físico. [Identidad de los medios](evidence/internal-built-classic-r1/media.json)
[Notepad ATA](evidence/internal-built-classic-existing-r1/result.json)
[Arranque USB](evidence/internal-built-classic-usb-boot-r1/result.json).

El CD de prueba `build/wine-classic/classic-cd-r1/classic.iso` mide
549.453.824 bytes. Se verificaron el catálogo BIOS El Torito, los CRC
de los 3.813 archivos de los paquetes BKL3 extraídos de la ISO y el hash
de los 1.816 archivos instalados por el staging de Classic. Todos los
archivos del runtime auditado están en `WINE.BKL`. QEMU sin disco duro
mostró el instalador de texto. La prueba copió el bootstrap a un ATA
vacío de 1.536 MiB. El disco arrancó sin CD y abrió el asistente gráfico.
La primera extracción llegó al 99 % antes del plazo de 650 s del ensayo.
El reintento sobre el mismo ATA completó los cuatro paquetes y activó el
arranque normal. Coincidieron por SHA-256 los 1.816 archivos de Classic
incluidos en el manifiesto de staging. Notepad pasó teclado, portapapeles,
descarte y cierre 0 desde una copia de ese disco en QEMU a 512 MiB.
[Verificación](evidence/classic-cd-r1/image.json)
[Arranque sin disco](evidence/classic-cd-r1/diskless-screen.png)
[Bootstrap confirmado](evidence/classic-cd-r1/bootstrap-progress-late.png)
[Asistente gráfico desde ATA](evidence/classic-cd-r1/firstboot-welcome.png)
[Extracción al 99 %](evidence/classic-cd-r1/firstboot-last.png)
[Instalación completada](evidence/classic-cd-r1/firstboot-retry-last.png)
[Verificación del ATA instalado](evidence/classic-cd-r1/installed.json)
[Notepad desde el ATA instalado](evidence/classic-cd-installed-notepad-r1/result.json).

`make iso` usa la imagen ATA Full de forma predeterminada. Para construir
un CD de otro perfil, asignar `ISO_PAYLOAD_IMG` a su imagen ATA compilada
y rutas propias a `ISO_IMAGE`, `ISO_BOOT_IMG` e `ISO_ROOT`. El asistente
ofrece instalar u omitir el paquete Wine del CD. El perfil del paquete
se elige al generar la ISO.

### Recuperación con la imagen Full conservada

Conservar la imagen ATA Full como segunda opción de arranque y guardar
los datos del invitado de prueba antes de cambiar de medio. La imagen Full
de referencia `build/bleskernos-ata-user.img` conservó el SHA-256
`deab324699b7ca1235d4ad578c0f0e7f59f36152de0ac0736ec386acf2634f40`.
Su copia de diagnóstico arrancó y completó Notepad por USB UHCI.
Queda pendiente automatizar la recuperación de Full dentro de una
instalación reducida conservando los datos nuevos del prefijo.
[Control Full](evidence/internal-full-usb-gui-control-r1/result.json).

### Pentium II y Pentium III emulados

El Pentium II de QEMU tenía FXSR pero carecía de SSE. El kernel de
referencia falló con `#UD` al ejecutar `LDMXCSR`. Tras comprobar SSE antes
de cargar MXCSR, el escritorio alcanzó reposo con `FXSAVE SSE=0` en
Pentium II y `FXSAVE SSE=1` en Pentium III, ambos a 256 MiB. La prueba
de Notepad en Pentium II lanzó el PE y agotó 290 s sin primera superficie.
Los modelos 486 y Pentium
del ensayo de referencia fallaron en `CMOVA` dentro de `mm_boot_snapshot`.
[Pentium II](evidence/native-fxsr-sse-gate-r1/pentium2-result.json)
[Pentium III](evidence/native-fxsr-sse-gate-r1/pentium3-result.json)
[Notepad Pentium II](evidence/classic-notepad-pentium2-r1/failure.json)
[Kernels e imagen](evidence/native-fxsr-sse-gate-r1/kernels.json).
