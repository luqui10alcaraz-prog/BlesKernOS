# Protocolo de pruebas

## TCG y WHPX en el candidato Core PIC del 29 de noviembre de 2026

En Windows, QEMU 10.1.94 (10.2.0-rc4) con WHPX y el controlador de
interrupciones predeterminado quedó en la espera de F8 con un error de
inyección `c0350005`. Con `-machine pc,kernel-irqchip=off`, Vision llegó
a reposo con Pentium III y Westmere. El runner elige esa opción con
`--accel whpx`. Para reproducir el bloqueo puede solicitarse
`--irqchip default`.

Con 192 MiB, una vCPU, IDE en snapshot, VGA estándar y arranques separados,
la prueba automatizada de WordPad registró estos tiempos desde el inicio
del launcher hasta la primera superficie. Cada combinación abrió y
editó el documento, guardó un RTF con negrita, lo reabrió y salió con
código 0.

| Acelerador | CPU solicitada | Tiempo del host | CPU del proceso QEMU |
|---|---|---:|---:|
| TCG de un hilo | Pentium III | 36,34 s | 36,33 s |
| WHPX | Pentium III | 3,56 s | 3,63 s |
| TCG de un hilo | Westmere | 31,50 s | 31,52 s |
| WHPX | Westmere | 3,56 s | 3,53 s |

El doble clic en WordPad desde el Explorador se repitió con Pentium III
y copias idénticas por SHA-256. QMP midió el intervalo desde antes de
enviar el doble clic hasta la primera superficie.

| Acelerador | Tiempo del host | CPU de QEMU | Lecturas IDE | Tiempo acumulado de lecturas IDE |
|---|---:|---:|---:|---:|
| TCG de un hilo | 31,89 s | 31,48 s | 69,92 MiB en 2.071 operaciones | 132 ms |
| WHPX | 4,75 s | 4,22 s | 75,86 MiB en 2.226 operaciones | 158 ms |

WHPX redujo 6,7 veces el tiempo del doble clic con más lecturas IDE.
El contador IDE registra el tiempo acumulado de las operaciones, sin
atribuir el tiempo que el invitado dedica a procesarlas. El tramo más
largo del invitado fue desde el proceso creado hasta la primera
superficie (30,22 s en TCG y 2,94 s en WHPX). Esa diferencia acota
dónde instrumentar los próximos perfiles.

La CPU del proceso suma tiempo de usuario y kernel de sus hilos. La
prueba no mide por separado el tiempo del hipervisor. Las muestras de
arranque se hicieron en el mismo Ryzen 7 5700G con invitados reiniciados
y una muestra por configuración. La caché de archivos de Windows
quedó en su estado normal. Siguen pendientes las repeticiones en
caliente, la latencia de entrada y la medición en un Pentium III físico.
Los comandos, hashes, marcas de serie y contadores del doble clic están en
[la evidencia de la comparación](evidence/whpx-ab-2026-11-29/summary.json).

## Matriz de RAM de la reanudación

Las copias en `build/wine-classic/resume-reclaim-ab` conservan sus
manifiestos de kernel y origen. Desde WSL se puede repetir el ciclo de
Core PIC con el kernel de medios y la misma imagen de referencia.

```sh
work=build/wine-classic/resume-reclaim-ab
python3 tests/kernel/run_wine_gui_smoke.py \
  --base build/wine-classic/memory-audit-pic-base-r2/test.img \
  --kernel-dir "$work/kernel-pressure-cache" \
  --out "$work/160-pic-repeat" --ram 160 --smp 1 --accel tcg \
  --no-cpu-debug --lifecycle --cycles 2 --timeout 360 --observe-heap-pressure
```

Para capturar los propietarios del pool, usar un kernel congelado
compilado con `WINE_MEMORY_AUDIT=1 WINE_PAGER_COMPACT=1` y añadir
`--memory-audit`. Las pausas y las lecturas del perfilador afectan los
tiempos. El contador `clean_file_evictions` permite distinguir la
presión del pool de las liberaciones normales durante el cierre.
Los contadores IDE acumulados hasta cada superficie incluyen arranque
del invitado y actividad anterior. `first_launch_resources` contiene
los dos puntos necesarios para restar la actividad anterior al launcher
en el primer ciclo. Los tiempos de CPU corresponden a QEMU.

`--winemine-game` comprueba un repintado tras el clic y la restauración
de los píxeles con F2. Para investigar audio se puede compilar
`audio-compat.c` con `-DBK_AUDIO_PAUSE_PROBE=1`, capturar mediante
`classic-boot-baseline.py --capture-ac97` y analizar con
`wine_audio_report.py`. La duración de los tramos identificables depende
del criterio del detector, la pausa solicitada y la emulación AC97.


Ejecutar desde la raíz. Cada salida debe ser nueva: los runners rechazan
sobrescrituras para preservar evidencia. No ejecutar varias VM de validación
simultáneamente; no detener las VM del usuario.

```sh
python ports/wine/scripts/classic-audit.py --rootfs ports/wine/package/wine-11.0-i386/rootfs --output build/wine-classic/new-original.json
python ports/wine/tests/test_classic_tools.py
python tests/kernel/test_wine_boot.py
python ports/wine/scripts/classic-boot-baseline.py --image build/bleskernos-ata-user.img --out build/wine-classic/new-boot64 --ram 64 --seconds 120
```

Los dos primeros scripts y el runner TCG funcionan en Windows con Python/QEMU.
La prueba de política necesita GCC (ejecutada aquí desde WSL).

Inventario del disco instalado, lectura sin montar:

```sh
python ports/wine/scripts/classic-image-audit.py --image build/bleskernos-ata-user.img --output build/wine-classic/new-installed.json
python ports/wine/scripts/classic-stage-profile.py --base build/bleskernos-ata-user.img --inventory build/wine-classic/new-installed.json --profile classic --out build/wine-classic/new-profile-image
```

El staging comprueba identidad del disco y bytes retirados, escribe una copia
nueva y verifica BFS4. La capacidad raw permanece fija; medir bytes lógicos,
extents y bloques libres separadamente. No tocar una copia con `INCOMPLETE`.

Para seleccionar un perfil desde Make con una imagen Full existente:

```sh
make wine-profile-classic WINE_PROFILE_SOURCE=build/bleskernos-ata-user.img WINE_PROFILE_OUT=build/wine-profiles
```

También están disponibles `wine-profile-core` y `wine-profile-full`. El
destino debe ser nuevo. Para agregar componentes, pasar sus nombres separados
por espacios en `WINE_PROFILE_EXTRAS`. El resultado está en
`build/wine-profiles/wine-profile-classic/test.img` con estos argumentos.

Para repetir las muestras Notepad en WSL/Linux, compilar el fixture nativo
`ports/wine/tests/classic-baseline.c` a objeto i386 BEX con las mismas opciones
del Makefile: freestanding, sin PIC/PIE/stack protector, headers del kernel,
`-march=pentium3 -mfpmath=387 -mno-sse -mno-sse2 -Os`.
Compilar `tests/userland/wine_memory_probe.c` como ELF i386 estático sin libc.
Los artefactos actuales están en `build/wine/classic-{baseline.o,probe.elf}`.
Para trazas, compilar una copia de `ports/tinyx/wine-launch.c` cambiando solamente
la asignación inicial a `diagnostics = 1 || getenv(...)`. El runtime normal
permanece sin trazas; conservar hash/fuente de esa copia y no distribuirla.
El argv nativo contiene una sola cadena: el fixture pasa solamente la ruta EXE,
no opciones y programa unidos.

```sh
python ports/wine/scripts/classic-stage-baseline.py --base build/bleskernos-ata-user.img --out build/wine-classic/new-stage --fixture build/wine/classic-baseline.o --probe build/wine/classic-probe.elf --diagnostic-launcher build/wine/classic-launch.elf
python ports/wine/scripts/classic-boot-baseline.py --image build/wine-classic/new-stage/test.img --out build/wine-classic/new-notepad --ram 256 --seconds 180 --until "[CLASSIC] DONE"
python ports/wine/scripts/classic-summarize.py --run build/wine-classic/new-notepad --output build/wine-classic/new-notepad-summary.json
```

Un marcador del fixture solo confirma observaciones; errores Wine se registran
como fallo. No declara funcionalidad. El runner preserva hash del disco base y
QEMU usa overlay temporal. El staging copia antes de modificar STARTUP.INI y
agregar fixtures; conservar la imagen de diagnóstico identificada por hash.

Prueba funcional preexistente: `tests/kernel/run_wine_gui_smoke.py`, con
`--base`, `--out` nuevo, `--ram 256 --smp 1 --kernel-dir build`. Usa KVM y QMP,
comprueba píxeles de teclado/portapapeles y reinicio de Vision. Sus tiempos
incluyen observación y no se comparan como rendimiento con TCG.
Cuando KVM no tenga permisos, agregar `--accel tcg --no-cpu-debug`;
la CPU predeterminada pasa a pentium3. KVM/host conserva su comportamiento
anterior por defecto. Se registra `qemu-command.json` en la salida.

Empaquetado candidato, sin editar Full:

```sh
python ports/wine/scripts/classic-package.py --package ports/wine/package/wine-11.0-i386 --audit docs/wine-classic/evidence/package-original.json --profile classic --out build/wine-classic/new-classic
```

`--profile core|classic|full`; `--with-component sdk|manuals|d3dx9|modern-d3dx` repetible;
`--plan-only` no copia archivos. No instalar directorios con `INCOMPLETE`.
Las dependencias dinámicas impiden podar DLL con solo el cierre estático.
Para los perfiles v1, generar el inventario con la versión que lee imports
Win32 en módulos ELF. Full incluye todos los componentes. Classic conserva
D3DX9, y Core lo agrega mediante `--with-component d3dx9`. Ambos ofrecen
D3DX10/11 y D3D12 con `--with-component modern-d3dx`.

La opción `--lifecycle` del runner GUI comprueba entrada y portapapeles,
cierra Notepad con el diálogo de descarte y toma muestras globales antes
de abrir, con la ventana activa y dos veces después de cerrar. El siguiente
ciclo se abre en el mismo invitado. Usar TCG, 256 MiB, un vCPU y un
`--kernel-dir` fijo para comparar los ensayos actuales. Las muestras
incluyen sobrecarga del monitor y los tiempos de cierre incluyen QMP.

Para investigar memoria retenida, añadir `--frame-owners --cycles 1`.
El monitor pausa el invitado después de cada muestra solicitada por el host
y genera `frame-owners-*.json`. El informe cruza el mapa del asignador con
metadatos del paginador, caché VFS activa e inactiva, tablas de páginas y
mapeos Linux. Deduplica los marcos físicos y deja un saldo sin atribuir.
Si el tamaño VFS del ELF congelado no coincide con el de las fuentes, omite
los nombres de archivo. Usar esta variante para diagnóstico, ya que las
pausas cambian la latencia del ensayo.

La variante A/B de la recolección se construye con el mismo árbol y guarda
`kernel.bin`, `kernel.elf` y `stage2.bin` antes y después del cambio en
el supervisor del escritorio. Ejecutar el runner para ambos conjuntos con
`--base build/bleskernos-ata-user.img --ram 256 --smp 1 --accel tcg
--no-cpu-debug --lifecycle --cycles 1 --frame-owners`, cambiando únicamente
`--kernel-dir` y `--out`. El resultado requiere cierre funcional y
compara la muestra tardía, marcos, espacios y tareas zombis.

El probe DirectDraw compara los 65.536 píxeles de una superficie destino después de
`Lock → Blt → Lock`. Compilar `ports/wine/tests/graphics-compat.c` con MinGW
i686, `-DBK_GRAPHICS_COMPAT_DEFAULT='"ddraw"'` y
`-lddraw -ldxguid -ld3d9 -lopengl32 -lgdi32 -luser32`. Para instalar el probe, usar
`classic-stage-baseline.py --guest-exe` y compilar el fixture nativo con
`-DCLASSIC_BASELINE_TARGET='"/SYSTEM/TEST/CLASSICWIN.EXE"'`.
El selector `ddraw-extra` añade DirectDraw legado, superficie primaria,
asociación de clipper, BltFast con color key y paleta de 8 bits. El
selector `ddraw-display` prueba modo exclusivo de 640×480×16, flip,
lectura del frente y restauración del modo. El selector `d3d9`
verifica un clear con lectura del render target.
Verificar el resultado con estos marcadores:

```sh
python ports/wine/scripts/classic-boot-baseline.py --image build/wine-classic/ddraw-classic-stage/test.img --out build/wine-classic/new-ddraw --ram 256 --seconds 150 --until "[WINE:DESKTOP] rootless app status=0" --require "[COMPAT:DDRAW] PASS lock-blit-read pixels=65536" --require "[WINE:STAGE] TARGET exited raw=0 code=0 signal=0"
```

Pendiente: congelar imagen, prefijo, kernel y compilador; repetir al menos
tres arranques nuevos por configuración y varias aperturas en el mismo guest;
separar primer uso, frío, caliente y procesos adicionales. Instrumentar bloque
con QMP y contadores guest sin duplicar operaciones; medir cierre normal,
rehuso de recursos y presión de RAM/swap. TCG Pentium III no certifica hardware
físico ni ausencia de instrucciones nuevas de todas las dependencias.
