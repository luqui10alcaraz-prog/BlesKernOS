# Auditoría prioritaria de memoria física de Wine

## Cierre de las optimizaciones de memoria

Ensayos A/B del 29 de noviembre de 2026 con Core PIC r2 a 192 MiB.
Cada variante arrancó en frío con el mismo disco ATA base, perfil de
QEMU Pentium III, fixture, prefijo y modo de pantalla de la segunda
auditoría. El candidato de Vision se comparó con el control original.
El candidato de inodos incorporaba la caché adaptable y se comparó
con esa variante. Todas las cifras son MiB de RAM física administrada
usada, reconstruida a partir de capturas de la máquina pausada.

| Variante | Consola | Vision recién iniciado | Vision a 30 s | Notepad a 30 s | WordPad a 30 s | Wine cerrado a 30 s |
|---|---:|---:|---:|---:|---:|---:|
| Control | 12,730 | 25,629 | 25,629 | 85,872 | — | 25,635 |
| Caché inicial adaptable | 8,710 | 25,302 | 25,629 | 85,845 | — | 25,635 |
| Staging local de Vision | — | 21,170 | 23,798 | 84,006 | — | 23,800 |
| Caché adaptable e inodos bajo demanda | 5,732 | 22,654 | 22,654 | 82,921 | — | 22,664 |
| Las tres juntas, candidato retirado | 5,732 | 20,496 | 20,824 | 81,051 | 82,621 | 20,830 |
| Caché adaptable y staging de Vision, conservados | 8,710 | 23,798 | 23,798 | 84,002 | 85,541 | 23,800 |

La serie combinada repitió el cierre de WordPad y llegó también a 20,830 MiB.
El control de WordPad de la segunda auditoría midió 87,415 MiB. Los valores
de la tabla son capturas puntuales. En todas coincidieron el bitmap y el
contador del pool, con cero marcos del pool sin atribución.

La variante conservada pasó dos ciclos de Notepad con escritura, copia,
pegado, descarte del documento y cierre normal. También pasó raster
nativo a 16 MiB, Vision a 192 MiB en 8, 16, 24 y 32 bpp y la regresión
host de lectura anticipada de BFS4. Las dos ejecuciones de Notepad
salieron con 0.
Durante la limpieza del segundo cierre Wine emitió diagnósticos de SEH
y descriptores en sus hilos auxiliares. Finalizaron el launcher y las
dos muestras de cierre.

La reconstrucción final con
`make WINE_PAGER_COMPACT=1 build/kernel.bin build/stage2.bin build/system/services/vision.o`
reprodujo los hashes del kernel, Stage 2 y Vision usados por la
variante conservada.

- **Caché BFS4.** Se asigna tras conocer el modo de arranque. Cuando el
  kernel contabiliza al menos 128 MiB, recuperación recibe 1.024 entradas
  y el escritorio 2.048.
  Los umbrales de equipos con menos RAM y la reducción bajo presión siguen
  vigentes. La consola ahorró 4,020 MiB y registró en ambos arranques
  5.411.840 bytes y 2.363 lecturas IDE. Con Notepad estable registró
  83.084.288 bytes y 5.178 lecturas en ambos casos.
- **Vision.** El pintor propio y síncrono reutiliza su superficie de
  composición a color directo. Los pintores de otros procesos y la ruta
  indexada de 8 bpp conservan su staging. En reposo el payload gráfico
  bajó de 5.760.000 a 3.840.000 bytes. El ahorro estable del sistema fue
  1,831 MiB. La primera superficie de Notepad pasó de 26,860 a 27,460 s en
  esta pareja. Son tiempos del invitado de una apertura por variante.
- **Tabla de inodos.** BFS4 valida al montar los registros en uso y carga
  sus bloques en lotes. Lee un bloque vacío al asignarle su primer inodo
  y libera el último bloque vaciado una vez confirmada la transacción.
  El formato de disco es el mismo. Se observaron 259 bloques residentes
  de 1.024. Frente a la caché adaptable sola, el ahorro fue 2,978 MiB
  en consola y 2,975 MiB en Vision estable. Las lecturas IDE al llegar a
  Vision estable bajaron de 13.028.352 a 6.769.664 bytes. La primera
  superficie de Notepad llegó en 26,330 s, frente a 26,870 s.
  El candidato se retiró. Dos ejecuciones interactivas con la tabla dispersa
  terminaron antes de crear la ventana, una con Vision original. En ambas
  se registró `wineserver: chdir to server dir: No such file or directory`
  y el proceso objetivo salió con 0. Otra ejecución combinada abrió la
  segunda ventana pero dejó de mostrar caracteres tras los tres primeros.
  El control y el candidato aislado de Vision completaron los dos ciclos.
  La comparación justifica la retirada preventiva y deja abierta la
  atribución exacta del fallo de directorio. El candidato había aprobado
  786 interrupciones de escritura sectorial, 90 errores de escritura
  durante renombrado, remontaje, desfragmentación y swap BFS4.
- **Heap de procesos.** En la captura de Notepad a 256 MiB de la segunda
  auditoría, las pilas de kernel de los hilos sumaron 7,172 MiB de los
  13,696 MiB atribuidos a procesos. Los líderes de Wine tienen 128 KiB
  utilizables y muchos hilos auxiliares 64 KiB. Las llamadas emuladas
  comprueban el margen de pila y faltan máximos observados por hilo.
  Se cerró la investigación puntual sin reducir ese margen.

[Capturas A/B y resultados de regresión](evidence/priority-memory-2026-11-29/summary.json).

## Segunda auditoría de Core PIC

La serie del 29 de noviembre de 2026 usa la imagen ATA Core PIC r2,
el mismo prefijo existente, QEMU TCG Pentium III con una CPU, VGA std
a 800×600×32 e IDE. A 192 y 256 MiB se cargó el último kernel de los
medios, `kernel-cd-file-modes`, con el paginador compacto y las ranuras
de señales. A 128 MiB se usó `kernel-policy-128-signal-slab`, el kernel
de diagnóstico con el reparto bajo, el límite ampliado de tareas y
la habilitación de Wine. Esa fila describe el experimento de baja
memoria y conserva la distinción con el binario de distribución.

Cada carga empieza en un invitado nuevo desde una copia del mismo ATA.
La consola usa `RECOVERY.NEXT` y se muestrea con el filesystem montado,
antes de que arranquen Vision y los servicios específicos del escritorio.
En las otras copias se toma una captura al observar `DESKTOP RELEASED`
y otra 3.000 ticks después. En el Pentium III del ensayo el PIT tiene
100 Hz. Notepad y WordPad se dejan abiertos y vacíos durante otros
3.000 ticks. Se cierran por Alt+F4 y se muestrea 30 segundos después de
la salida normal del launcher. La carga de Wine sin ventana usa
`--warmup`, que deja TinyX y los servicios iniciados tras finalizar el
probe oculto de User32 y GDI. Cada aplicación arranca en su propio
invitado frío.

El perfilador toma RAM física con QMP y reconcilia el bitmap con el
contador del pool. El total contable es payload del heap más cabeceras
y marcos del pool. La medida por marcos también cuenta las páginas
únicas cubiertas por esos payloads. Las vistas PSS, DLL y superficies
se cruzan con las partidas de los asignadores. Para PSS se divide cada
marco entre los PID que lo mapean. Para DLL se cuenta una vez cada
marco de ese archivo aunque aparezca en varios PID. Los subtotales
dentro de esas vistas se conservan como atribución de la misma RAM.

[Comparación de capturas y desgloses](evidence/second-memory-audit-2026-11-29/comparison.json)
[Geometría de metadatos BFS4](evidence/second-memory-audit-2026-11-29/bfs4-mount-geometry.json)
[Conciliación y comprobaciones de estado](evidence/second-memory-audit-2026-11-29/reconciliation.json).

### Estados comparables

MiB físicos administrados según el contador reconstruido. La
columna de 128 MiB corresponde al kernel de diagnóstico.

| Estado | 128 MiB | 192 MiB | 256 MiB |
|---|---:|---:|---:|
| Kernel y terminal de recuperación, sin Vision | 6,701 | 12,730 | 12,730 |
| Vision recién liberado, rango de tres arranques | 15,455–19,544 | 25,596–25,629 | 21,484–25,629 |
| Vision estable, 30 s | 19,537 | 25,629 | 25,629 |
| Wine inicializado, sin ventanas publicadas | 67,358 | 73,423 | 73,439 |
| Notepad abierto, 30 s | 79,765 | 85,825 | 85,829 |
| WordPad abierto, 30 s | 81,319 | 87,415 | 87,313 |
| Wine cerrado, 30 s después de cada aplicación | 19,547 | 25,635 | 25,635 |

A 128 MiB se repitió la consola y el escritorio con el kernel de
distribución y sin el fixture que espera lanzar Wine. El control
registró **6,701 MiB** en consola y **19,387 MiB** tanto al liberar
Vision como a los 30 segundos. Las tres capturas conciliaron el pool.
La diferencia de 0,150 MiB frente al escritorio experimental incluye
el cambio de kernel y la presencia del fixture. La política del
kernel de distribución exige más de 128 MiB reportados por E820 para
iniciar Wine.
[Control nativo a 128 MiB](evidence/second-memory-audit-2026-11-29/native-control-128/result.json).

El rango de Vision recién liberado refleja qué parte de la primera
pintura había terminado cuando QMP detuvo cada invitado. En el extremo
bajo de 256 MiB, los buffers gráficos identificados todavía sumaban
1.920.000 bytes. A los 30 s sumaban 5.760.000 bytes en los tres
arranques. Wine sin ventanas conservó ese mismo subtotal gráfico,
sin buffers de ventanas Wine publicados.

En las 36 capturas de la matriz, el bitmap y el contador del pool
coincidieron, con cero marcos del pool sin atribuir. Con Notepad a
256 MiB se reconstruyeron 85,829 MiB usados, 106,046 libres
administrados y 63,624 fuera del asignador. La suma coincide con
255,499 MiB registrados por el kernel a partir de E820. La segunda
medida, por páginas físicas únicas, dio 85,891 MiB usados. Los seis
cierres quedaron sin tareas Wine o TinyX, sin mapeos administrados
de usuario y con cero zombis. El aumento contable frente al
escritorio estabilizado fue de unos 6 KiB a 192 y 256 MiB y 10 KiB
a 128 MiB.

Frente a la auditoría original de Core estándar a 256 MiB, el
escritorio estable pasó de 26,622 a 25,629 MiB. Notepad estable
pasó de 132,290 a 85,829 MiB, una reducción de **46,461 MiB** en el
contador reconstruido. Por páginas físicas únicas pasó de 132,375
a 85,891 MiB, una reducción de **46,484 MiB**. La muestra
posterior al primer cierre pasó de 26,778 a 25,635 MiB. La comparación
acumula cambios en runtime, kernel y fixture, por lo que la diferencia
total no corresponde a un A/B de una sola optimización.
[Auditoría original de Core](evidence/memory-audit-r1/comparison.json).

### Diez partidas principales a 256 MiB

MiB contables con una aplicación abierta y estable durante 30 segundos.
Las filas son disjuntas. Los metadatos BFS4 se descontaron de «otros»:
se reconstruyeron a partir del superbloque y del código exacto del
montaje. Los 16.384 inodos reservan 4 MiB en la tabla. Los bitmaps,
los cuatro vectores por inodo y la tabla hash completan 4,402 MiB.

| Partida | Notepad | WordPad |
|---|---:|---:|
| Pool de páginas privadas del paginador | 23,523 | 24,094 |
| Heap de procesos e hilos | 13,696 | 13,696 |
| Páginas limpias en caché del paginador | 10,949 | 11,953 |
| Heap gráfico de Vision y superficies | 8,868 | 8,868 |
| Caché BFS4 y lectura anticipada | 8,102 | 8,102 |
| Otros payloads de heap | 6,730 | 6,605 |
| Metadatos del volumen BFS4 montado | 4,402 | 4,402 |
| Metadatos del paginador en el pool | 4,055 | 4,074 |
| Otros payloads de heap VFS | 2,519 | 2,527 |
| Mapeos compartidos administrados por VFS | 1,270 | 1,270 |

El heap completo, incluidas sus cabeceras, ocupa 45,017 MiB con
Notepad y 44,899 MiB con WordPad. Las tablas de páginas de procesos
ocupan 0,684 y 0,691 MiB respectivamente. Las tablas del kernel tienen
8 KiB en el pool en ambos casos. La etiqueta de controladores en el
heap suma 0,677 MiB y el bloque DMA ATA agrega 0,125 MiB. Los rangos
enlazados de imagen y BSS del kernel de distribución suman 2,789 MiB
en la memoria excluida de los asignadores. La reserva externa incluye
además ventanas de direcciones e I/O.
[Símbolos del kernel](evidence/second-memory-audit-2026-11-29/kernel-cd-file-modes-link-footprint.txt).

En la muestra de Notepad, los mapeos de usuario cubren 43,660 MiB
únicos, con 15,730 MiB presentes en más de un PID y 27,930 MiB con
un único PID. En WordPad son 45,480, 15,906 y 29,574 MiB. Un marco con
un único PID puede seguir respaldado por un archivo limpio. La
partida recuperable visible en ambos casos suma 10,949 y 11,953 MiB
de caché limpia e inactiva elegible para recuperación. El pinning y
la política de reemplazo determinan cuánto puede liberarse bajo
presión. El recorte posible de BFS4 se evalúa por separado.

En Notepad a 256 MiB, los principales PSS son `wineserver` 7,925 MiB,
TinyX `XFBDEV` 6,078, Notepad 5,932 y Explorer 5,289. Los dos PID que
mapean `winedevice.exe.so` suman 3,754 y 2,757 MiB. Los PID de PlugPlay,
SCM y RPCSS miden 3,045, 2,864 y 2,095 MiB. El launcher suma 2,221
MiB y `svchost.exe.so` 1,699. La identificación procede de mapeos
ejecutables observados. La vista por PID conserva aparte el heap
etiquetado, las pilas y los hilos. Para los procesos BEX nativos,
la vista identifica tareas y heap de propietario aunque el recorrido
de PTE Linux no les asigne PSS.

Por archivo, destacan `win32u.so` con 1,406 MiB, `libc.so.6` con
0,977 y `kernelbase.dll.so` con 0,793. Siguen `ntdll.dll.so` y
`rpcrt4.dll.so` con 0,688 cada uno, `ucrtbase.dll.so` con 0,680,
`ntdll.so` con 0,574, `user32.dll.so` con 0,555,
`msvcrt.dll.so` con 0,512 y `libfreetype.so.6` con 0,504.
Cada captura completa conserva los archivos individuales, los
procesos que los mapean, los marcos privados y los PTE sucios.
[Notepad a 256 MiB](evidence/second-memory-audit-2026-11-29/256/256/notepad/notepad-stable-30s.json)
[WordPad a 256 MiB](evidence/second-memory-audit-2026-11-29/256/256/wordpad/wordpad-stable-30s.json).

### Oportunidades y prioridades

| Oportunidad | Base medida en esta serie | Ahorro potencial para ensayar |
|---|---|---|
| Caché BFS4 en consola y al montar | 8,039 MiB en consola a 192 y 256 MiB, 2,010 a 128 MiB. La geometría de montaje añade 4,402 MiB en las tres cargas | 4,020 MiB si la consola empieza con 1.024 entradas. Medir lectura/escritura y expansión bajo carga |
| Tabla de inodos BFS4 bajo demanda | 4,000 MiB reservados para los 16.384 inodos. Los índices y bitmaps añaden 0,402 MiB | 2–3 MiB según el tamaño de la caché de inodos y la representación de índices. Verificar montaje, journaling y E/S |
| Staging y caché de pintura del escritorio Vision | Tres asignaciones distintas de 1.920.000 bytes en reposo, con 5,493 MiB sumados dentro de la etiqueta gráfica | 0,9–1,8 MiB si se acota el staging a regiones sucias o se reutiliza parte de un buffer completo. Verificar transparencias y cambios de modo |
| Tablas nativas de tareas y espacios de paginación | 0,658 MiB estáticos entre `tasks` y `g_process_spaces` en el ELF más reciente | 0,4–0,6 MiB de BSS en reposo con reservas por demanda. El pool solo ganaría esos bytes si se recupera el rango físico en el diseño de arranque |
| Copias privadas idénticas de archivo en Wine | 0,766 MiB de copias adicionales byte a byte con el mismo archivo y offset en Notepad, 0,781 en WordPad | Hasta ese subtotal en esas capturas. La elegibilidad depende de permisos, vida útil y preservación de copy-on-write |

La primera prueba del Goal debe medir una caché inicial menor en la
consola y su coste de E/S. El recorte fijo previo a 512 entradas
aumentó las lecturas al abrir Wine, así que la prueba de consola
debe usar un arranque y una carga nativa representativos. Luego
conviene evaluar el staging completo del escritorio y la tabla de
inodos, que pesan incluso con Wine cerrado. En Wine, los 23,523 MiB
privados merecen atribución por tipo de mapeo y ciclo de vida antes
de cambiar el cargador. Los marcos idénticos cuantificados ofrecen
un primer control acotado. Las estimaciones se superponen y cada
una necesita su propio A/B.

### Reproducción de la segunda serie

Desde la raíz del repositorio en WSL, compilar el fixture una vez por
objetivo y usar carpetas nuevas para las salidas. El launcher de la
serie envía los marcadores de diagnóstico por serial. El lector de
QMP inspecciona el contenido sin activar la instrumentación del
kernel en 192 y 256 MiB.

```sh
set -e
w=build/wine-classic/second-audit-fixtures
prior=build/wine-classic/resume-reclaim-ab
mkdir -p "$w"
compile_fixture() {
  gcc -m32 -march=pentium3 -ffreestanding -fno-builtin -nostdlib -nostdinc \
    -Os -fno-pic -fno-pie -fno-stack-protector -I. -Ikernel/libc/include \
    "-DAUDIT_TARGET=\"$2\"" -c tests/userland/wine_memory_states.c -o "$w/$1.o"
}
compile_fixture notepad /SYSTEM/WINE/WINDOWS/SYSTEM32/NOTEPAD.EXE
compile_fixture wordpad /SYSTEM/WINE/WINDOWS/SYSTEM32/WORDPAD.EXE
compile_fixture warmup --warmup
TMPDIR=/dev/shm python3 tests/kernel/audit_wine_memory_states.py \
  --base "$prior/media-r2/core/ata.img" \
  --kernel "$prior/kernel-cd-file-modes" --ram 192 256 \
  --launcher "$prior/160-core-pic-cd-mode-restored/wine-launch-test.ELF" \
  --fixtures "$w" --out build/wine-classic/second-audit-repro
```

Para reproducir la fila experimental usar `--ram 128`,
`--kernel "$prior/kernel-policy-128-signal-slab"` y una salida nueva.

## Comparación de Full, Classic y Core

Los tres perfiles completaron dos ciclos de Notepad con escritura, copia,
pegado y cierre normal. Las cifras de memoria corresponden a MiB.

| Captura | Full | Classic | Core |
|---|---:|---:|---:|
| Escritorio nativo, contador reconstruido | 26,622 | 26,622 | 26,622 |
| Escritorio nativo, marcos físicos únicos | 26,637 | 26,637 | 26,637 |
| Mayor contador muestreado en el primer arranque | 135,338 | 133,082 | 133,090 |
| Notepad estable, contador reconstruido | 134,553 | 132,290 | 132,290 |
| Aumento del contador frente al escritorio | 107,931 | 105,668 | 105,668 |
| Notepad estable, marcos físicos únicos de ambos asignadores | 134,656 | 132,367 | 132,375 |
| Aumento de marcos físicos únicos frente al escritorio | 108,020 | 105,730 | 105,738 |
| Reposo posterior al primer cierre, contador reconstruido | 26,805 | 26,809 | 26,778 |
| Primera superficie de la segunda ejecución, contador reconstruido | 135,350 | 133,052 | 133,102 |

Classic y Core usaron aproximadamente 2,28 MiB menos de marcos físicos
administrados que Full en la muestra estable. La mayor diferencia
contable de ambos fue 1,457 MiB en el heap sin etiqueta específica,
seguida por 0,68 a 0,71 MiB en marcos privados del paginador. La serie
compara perfiles completos tal como se instalaron en sus imágenes. Hace
falta un A/B de una sola variable para atribuir esa diferencia a un
recorte concreto. Quedaron 132 KiB sin dueño identificado en el pool de
cada perfil, de los que 128 KiB ya estaban ocupados en reposo.
[Comparación con los desgloses ordenados](evidence/memory-audit-r1/comparison.json).

| Métrica observada | Full | Classic | Core |
|---|---:|---:|---:|
| Primer arranque a primera superficie, s del invitado | 77,860 | 42,410 | 45,130 |
| Segundo arranque a primera superficie, s del invitado | 61,100 | 47,380 | 45,620 |
| CPU de QEMU en el primer arranque, s del host | 80,84 | 42,93 | 45,69 |
| Lectura acumulada de IDE en el primer arranque, MiB | 71,635 | 55,020 | 55,535 |
| Escritura acumulada de IDE en el primer arranque, MiB | 7,450 | 4,861 | 5,004 |
| Archivos de `/OPT/WINE`, bytes lógicos | 370.407.108 | 280.996.938 | 262.346.102 |
| Extensiones de archivos de `/OPT/WINE`, bytes BFS4 | 378.839.040 | 285.700.096 | 266.956.800 |

CPU y E/S son del intervalo entre los dos marcadores de lanzamiento y
primera superficie, incluyendo el invitado, QEMU y la observación. Hubo
actividad de host distinta entre ejecuciones y una sola corrida por
perfil. Los tiempos son observaciones de esta serie diagnóstica. El
tamaño se obtiene de inodos regulares y extensiones en BFS4.
[Inventario de almacenamiento](evidence/memory-audit-r1/storage.json).

Full intentó iniciar Bluetooth y cargó 80 KiB residentes de
`winebth.sys.so` y `winebth.so` juntos aunque el arranque del servicio
falló. Las dos bibliotecas quedaron fuera de las capturas de Classic y
Core. Direct3D 12 y las variantes D3DX eliminadas no aparecen en la traza
de esta carga. El recorte de esas variantes ahorra almacenamiento en las
imágenes medidas. [Traza Full](evidence/memory-audit-r1/full/boot.log).

El inventario cruzó cada archivo regular de `/OPT/WINE` con los mapeos
muestreados y los nombres PE de la traza. En Full, 69 archivos tenían
páginas residentes en la muestra estable, 5 sólo aparecieron en otras
capturas, 58 sólo coincidieron por nombre PE en la traza y 3.369 quedaron
sin observación en este ensayo. Esas últimas rutas reúnen 313.252.535
bytes lógicos. El campo por archivo conserva sus capturas y bytes sucios
residentes. Las coincidencias por nombre identifican actividad del
cargador y pueden corresponder a más de un archivo del paquete.
[Inventario cruzado](evidence/memory-audit-r1/comparison.json).

`windowscodecs.dll.so` alcanzó 1.080 KiB y `wldap32.dll.so` 412 KiB
en muestras transitorias. `wininet.dll` aparece en la traza y sus ELF no
tuvieron páginas observadas. `winhttp`, `mshtml`, `bcrypt` y `winevulkan`
quedaron sin observación. `sechost` y `ws2_32` siguieron residentes,
junto con las dependencias de COM y RPC. Esta carga valida la selección
de candidatos, y cada recorte requiere pruebas de las API o aplicaciones
que podrían activarlo. [Auditoría de dependencias de arranque](INTERNAL_RUNTIME.md).

## Desglose de Full

Full, QEMU TCG Pentium III, 256 MiB, un vCPU, VGA estándar, IDE, el mismo
kernel congelado de las pruebas internas y prefijo existente. La imagen
fuente se abre mediante una copia temporal con escrituras en snapshot.
En esta ronda están habilitadas las trazas de DLL y servicios y el host
detiene brevemente el invitado para cada captura. Las cifras corresponden
a esta ejecución diagnóstica. La referencia anterior rondaba 27 y 132,5 MiB.

El escritorio antes del launcher registra 26,622 MiB en el contador
reconstruido del asignador. La primera superficie registra 135,338 MiB.
Después de 30 segundos con la ventana abierta registra 134,553 MiB,
un aumento de **107,931 MiB**. Las páginas físicas únicas de los dos
asignadores ocupan 134,656 MiB en esa captura. Tras el primer cierre
se observan 26,805 MiB en el contador reconstruido.

| Aumento del escritorio a Notepad estable | MiB |
|---|---:|
| Marcos privados del paginador | 57,867 |
| Caché limpia de archivos del paginador | 16,719 |
| Payload de heap etiquetado como procesos | 13,719 |
| Metadatos del paginador | 8,660 |
| Payload de heap sin etiqueta específica | 6,604 |
| Payload de heap etiquetado como VFS | 2,293 |
| Mapas compartidos VFS | 1,270 |
| Tablas de páginas de procesos | 0,691 |
| Metadatos de mapas virtuales Linux | 0,090 |
| Cabeceras de heap | 0,015 |
| Aumento en marcos de pool sin atribución | 0,004 |

Quedaron sin atribuir 33 marcos ocupados del pool en estado estable
(132 KiB), frente a 32 en reposo. El bitmap y el contador del pool
coinciden. En las vistas privadas del paginador, 39,027 MiB se asocian
a archivos y 18,840 MiB a regiones anónimas. El heap etiquetado como
GUI se mantiene en 10,699 MiB en ambas capturas. Esta etiqueta agregada
incluye la interfaz nativa. La vista de X11 es otra dimensión del
desglose y se solapa con las categorías del asignador.

La fracción libre que quedaba fuera del mayor hueco del heap era 0,010 %
en reposo y 1,718 % en estado estable. Esa medida de fragmentación
externa usa el total libre como denominador. En la captura estable se
identificaron 2.197 marcos de metadatos de regiones del paginador y
20 marcos de metadatos de archivos.

La instrumentación ampliada reprodujo y explicó esos 33 marcos en el
control Core más reciente. El búfer DMA de ATA ocupa 32 marcos desde el
reposo y aparece una tabla de páginas del kernel al abrir Notepad. La
captura estable del control concilia el pool con cero marcos sin atribuir.
La capacidad de 63,624 MiB fuera de los asignadores se conserva como
reserva contable del kernel.

En la misma captura de Core, las estructuras de regiones del paginador
ocupan 2.994.876 bytes en 2.194 marcos. El redondeo al asignar cada
región dejó 5.991.748 bytes de relleno, unos 5,714 MiB. Las 40.563
entradas sin mapeo activo se contabilizan dentro de las estructuras.
[Captura de Core estable](evidence/memory-audit-pic-r2/control/frame-owners-stable-30s.json).

| Vista residente en Notepad estable | MiB | De ellos, privados con bit dirty |
|---|---:|---:|
| `ucrtbase.dll.so` | 5,156 | 5,000 |
| `kernelbase.dll.so` | 5,086 | 4,938 |
| `msvcrt.dll.so` | 4,180 | 4,063 |
| `ntdll.dll.so` | 4,043 | 3,906 |
| `rpcrt4.dll.so` | 3,059 | 2,875 |
| `user32.dll.so` | 2,918 | 2,734 |

Los ocho ELF con mayor residencia en la captura llevan `DT_TEXTREL`.
[ELF instalados](evidence/memory-audit-r1/elf-relocations-full.json).

La vista proporcional reparte cada marco entre los PID que lo mapean.
El PID 15 de Notepad tenía 22,035 MiB mapeados, de los que 11,020 MiB
también aparecían en otros procesos. Su contribución proporcional fue
13,267 MiB.

| Proceso residente en Full estable | PID | PSS, MiB |
|---|---:|---:|
| Notepad | 15 | 13,267 |
| Explorer | 78 | 10,552 |
| `winedevice.exe` con WineBus y Bluetooth | 62 | 8,028 |
| wineserver | 20 | 7,029 |
| PlugPlay | 48 | 6,840 |
| XFBDEV | 13 | 6,826 |
| Segundo `winedevice.exe` | 35 | 6,041 |
| `services.exe` | 28 | 5,753 |
| RpcSs | 86 | 4,779 |
| `svchost.exe` con EventLog | 55 | 4,407 |
| Launcher de la prueba | 12 | 3,706 |

Wineboot se observó desde `startup-03` hasta `startup-13`. Su imagen ELF
llegó a 64 KiB residentes y dejó de aparecer antes de la muestra estable.
Wineserver se observó por primera vez en `startup-02`. En estado estable,
`wevtsvc.dll.so` tenía 28 KiB residentes. Las DLL `rpcrt4`, `ole32` y
`combase` tenían 3,059, 0,965 y 0,469 MiB residentes respectivamente.
Los procesos PE pueden
conservar el nombre Linux `wine-preloader`; los candidatos a ejecutable
se obtienen de los archivos con páginas residentes en cada PID.
Un mapeo de `ntoskrnl.exe.so` en `winedevice.exe` no identifica un
segundo proceso. Los nombres de servicios que comparten `svchost`
se contrastan con las trazas.

## Diagnóstico independiente de Core

Con `make WINE_MEMORY_AUDIT=1` los contadores de diagnóstico mantienen
el máximo continuo del pool y cuentan operaciones de carga, escritura
privada, COW, swap y clonación dentro del paginador. La compilación
normal conserva `WINE_MEMORY_AUDIT=0`. En un ciclo completo de Core,
con otro kernel y solamente `err+all`, el pool pasó de 35 a un máximo
de 22.692 marcos (88,641 MiB). Incluye transitorios entre capturas. El
máximo del heap y pool juntos sigue siendo el mayor valor observado.

Hasta la muestra estable hubo 12.108 copias COW, 328 primeras escrituras
directas en páginas de archivo, 6.415 cargas limpias, 17.319 copias privadas
durante la clonación y 11.296 páginas de archivo reutilizadas en las
clonaciones. Hubo cero lecturas de swap y el swap estaba desactivado.
Son eventos acumulados de todo el ciclo. Las páginas de tareas transitorias
pueden haber sido liberadas al tomar la muestra. [Capturas y contadores](evidence/memory-audit-core-diag-r2/memory-timeline.json).

En las dos categorías anteriores de clonación, el 39,5 % de los eventos
reutilizó una página limpia. Las copias privadas de `fork` representan
67,652 MiB de asignaciones acumuladas y las materializaciones COW
47,297 MiB durante el ciclo.

El cruce de offsets de archivo en esa captura estable muestra lo siguiente.

| Módulo de Core | Offsets privados modificados | Con destino de relocación en segmento de solo lectura |
|---|---:|---:|
| `ucrtbase.dll.so` | 160 | 148 |
| `kernelbase.dll.so` | 158 | 147 |
| `msvcrt.dll.so` | 130 | 121 |
| `ntdll.dll.so` | 126 | 119 |

Se observaron 6,324 MiB de marcos físicos adicionales con bytes idénticos
a otro marco del mismo archivo y offset. Es una coincidencia en una
captura, con las protecciones de cada mapeo intactas. El cruce de offsets
prioriza un A/B de Core con `--memory-pic`; la diferencia de RAM y sus
efectos sobre CPU, E/S y compatibilidad se medirán sobre el binario ejecutado.
[Cruce de ELF y PTE](evidence/memory-audit-core-diag-r2/relocation-overlap.json).

Los primeros ocho ELF compilados para el experimento PIC ya eliminaron
`DT_TEXTREL` y los destinos de relocación en segmentos de solo lectura.
En `ucrtbase.dll.so`, `kernelbase.dll.so`, `msvcrt.dll.so` y `ntdll.dll.so`,
el número de páginas de sólo lectura afectadas antes de empaquetar pasó
de 148, 147, 121 y 119 a cero. La verificación actual cubre los ELF
enlazados. Se completaron el build, el paquete y la imagen BFS4 de Core
con PIC. La imagen y el control tienen el mismo prefijo inicial, el mismo
conjunto de rutas instaladas y los mismos 19 ELF externos. El candidato
necesita conservar los mismos servicios durante la ejecución para
comparar RAM, CPU y E/S con Core estándar.
[ELF con y sin PIC](evidence/memory-audit-pic-r2/elf-textrel.json).
[Identidad de entradas del A/B](evidence/memory-audit-pic-r2/input-comparison.json).

```sh
LIBRARY_PATH="$enlaces_i386" LDFLAGS="-L$enlaces_i386" \
  python3 ports/wine/scripts/build-wine.py --work "$build_pic" \
  --archive "$tarball_wine11" --profile core --memory-pic --jobs 8
python3 ports/wine/scripts/package-wine.py --work "$build_pic" --output "$paquete_pic"
python3 ports/wine/scripts/classic-stage-built-runtime.py \
  --base "$imagen_full" --package "$paquete_pic" --profile core \
  --out "$imagen_pic" --kernel-dir "$kernel_diag" --source-date-epoch 1767225600
```

### Core estándar frente a Core con PIC

Los dos invitados usaron el mismo kernel diagnóstico y los mismos
fixtures. En la muestra estable se observaron Explorer, `services.exe`,
RpcSs, EventLog, PlugPlay, wineserver y TinyX en ambos. El pool concilió
todos sus marcos en las dos capturas estables.

| Métrica de memoria | Core estándar | Core con PIC |
|---|---:|---:|
| Marcos administrados en el escritorio, MiB | 26,633 | 26,637 |
| Marcos administrados en la primera superficie, MiB | 133,023 | 93,828 |
| Marcos administrados a los 30 segundos, MiB | 132,285 | 93,063 |
| Marcos administrados al aparecer la segunda ventana, MiB | 133,066 | 93,898 |
| Marcos administrados en reposo después del segundo cierre, MiB | 26,844 | 26,844 |
| Máximo continuo del pool hasta esa muestra, MiB | 88,680 | 45,957 |
| Marcos privados del paginador a los 30 segundos, MiB | 57,117 | 23,559 |
| Caché limpia del paginador a los 30 segundos, MiB | 16,641 | 10,949 |
| Copias COW acumuladas hasta esa muestra | 12.108 | 1.367 |
| Copias privadas en clonación hasta esa muestra | 17.327 | 4.475 |

La diferencia estable fue **39,223 MiB de marcos físicos administrados**
(29,65 % respecto al control). `ucrtbase.dll.so` pasó de 5.242.880 a
393.216 bytes privados residentes con bit dirty. `kernelbase.dll.so`
pasó de 5.177.344 a 360.448 y `ntdll.dll.so` de 4.128.768 a 229.376.
El cambio principal fue la caída de los marcos privados de archivo y de
la caché limpia. El tamaño lógico del árbol instalado pasó de 262.346.102
a 259.648.902 bytes en esta pareja.
[Control](evidence/memory-audit-pic-r2/control/frame-owners-stable-30s.json)
[Candidato](evidence/memory-audit-pic-r2/candidate/frame-owners-stable-30s.json).

Ambos completaron dos ciclos con escritura, portapapeles y cierre normal.
La diferencia al reaparecer la ventana fue 39,168 MiB. En el
primer arranque el candidato leyó 2,313 MiB más por IDE y realizó 42
operaciones de lectura menos. CPU y tiempos son observaciones de esta
pareja en QEMU con trazas y pausas de diagnóstico.

| Métrica de ejecución | Core estándar | Core con PIC |
|---|---:|---:|
| Primera superficie, s del invitado | 40,160 | 37,450 |
| Segunda ejecución a primera superficie, s del invitado | 41,440 | 39,880 |
| CPU QEMU entre launcher y primera superficie, s del host | 40,08 | 37,79 |
| Lectura IDE entre los mismos marcadores, MiB | 55,066 | 57,379 |
| Escritura IDE entre los mismos marcadores, MiB | 5,004 | 4,861 |

PIC sigue siendo una opción experimental de compilación. Full mantiene
su runtime y las compilaciones predeterminadas conservan la configuración
anterior. [Comparación A/B completa](evidence/memory-audit-pic-r2/comparison.json).

En Core con PIC, el fixture OLE guardó y recargó un `.lnk`. El fixture
WinMM reprodujo PCM por AC97 y recibió la señal de fin de reproducción.
Ambos ejecutables terminaron con código 0. El WAV contiene 205 ciclos
identificables a 441 Hz en tramos interrumpidos.
[OLE](evidence/memory-audit-pic-r2/link/result.json)
[WinMM](evidence/memory-audit-pic-r2/winmm/result.json)
[Análisis de WAV](evidence/memory-audit-pic-r2/winmm/wave.json).

El primer intento en orden inverso falló antes de la primera ventana.
La traza registra carga de `explorer.exe` y `winex11.drv`, seguida del
mensaje genérico de `win32u` y salida de Notepad con código 1. La
ausencia de ventana invalida esa ejecución para comparar RAM y E/S en
estado estable. Se conserva el fallo de arranque para diagnóstico.
[Traza del intento](evidence/memory-audit-pic-reverse-failure-r1/boot.log).

La repetición en orden inverso pasó con las mismas imágenes y los
módulos de servicio requeridos. Volvió a medir una diferencia física
estable de **39,184 MiB**, con 132,305 MiB en Core estándar y 93,121 MiB
en Core PIC. La lectura IDE del primer arranque volvió a aumentar,
de 54,849 a 57,346 MiB. La CPU de QEMU hasta la superficie pasó de
38,08 a 35,68 s. Durante la espera posterior a la primera superficie,
QEMU consumió 8,15 s de CPU en 31,28 s para Core estándar y 7,98 s en
32,45 s para PIC. Esas ventanas incluyen las pausas y la observación.
[Repetición en orden inverso](evidence/memory-audit-pic-reverse-success-r2/comparison.json).

### Classic estándar frente a Classic con PIC

Ambas imágenes conservan los mismos 1.112 caminos del prefijo inicial,
19 bibliotecas ELF externas idénticas y el mismo conjunto de archivos
instalados. En las muestras estables se observaron los módulos de
servicio requeridos y Notepad. [Identidad de las entradas](evidence/memory-audit-classic-pic-r1/input-comparison.json).

| Métrica observada en QEMU con 256 MiB | Classic estándar | Classic PIC |
|---|---:|---:|
| Marcos físicos administrados a 30 s, MiB | 132,363 | 93,051 |
| Pico continuo del pool hasta esa muestra, MiB | 88,852 | 45,945 |
| Primera superficie, s del invitado | 44,090 | 42,330 |
| CPU de QEMU hasta primera superficie, s | 43,40 | 41,56 |
| Lectura IDE hasta primera superficie, MiB | 55,095 | 60,982 |
| Escritura IDE hasta primera superficie, MiB | 4,908 | 5,104 |
| Bytes lógicos del árbol Wine instalado | 280.996.938 | 277.816.250 |

La diferencia física estable fue **39,313 MiB** y el candidato leyó
5,887 MiB más en el primer arranque. Estas ejecuciones coincidieron con
otras pruebas locales, por lo que los tiempos son descriptivos.
Cada imagen completó dos ciclos con teclado, portapapeles y salida 0.
[Classic estándar](evidence/memory-audit-classic-pic-r1/o2/frame-owners-stable-30s.json)
[Classic PIC](evidence/memory-audit-classic-pic-r1/pic/frame-owners-stable-30s.json)
[Comparación A/B](evidence/memory-audit-classic-pic-r1/comparison.json).

```sh
python3 tests/kernel/wine_relocation_report.py --image "$imagen_core" \
  --snapshot "$salida_diag/frame-owners-stable-30s.json" --out relocation-overlap.json
```

Otra captura diagnóstica desglosó direcciones de buffers de Vision y X11
y las cotejó con los bloques del heap. El escritorio conservó sus tres
buffers de 1.920.000 bytes. Con Notepad se añadieron 695.388 bytes del
stream de ventana y 695.388 bytes del búfer temporal de `/dev/blesgfx`,
un aumento identificado de 1,326 MiB. Las pilas de tareas identificadas
en el heap crecieron 5,352 MiB. Estas partidas pertenecen al desglose del
heap. Las páginas de usuarios mapeadas por XFBDEV son una vista aparte.

En esa misma captura el PID 15 de Notepad reservaba 2.108,941 MiB de
espacio virtual Linux, 52,262 MiB comprometidos según la unión de VMA
accesibles y el `brk`, y 21,293 MiB de marcos únicos accesibles mapeados.
El cierre y el portapapeles pasaron, pero PlugPlay falló durante el
arranque. La muestra de 123,914 MiB de marcos administrados corresponde
a esa combinación de procesos. Queda fuera de la comparación de perfiles
y de cualquier estimación de ahorro.
[Desglose de buffers, pilas y VMA](evidence/memory-audit-core-diag-r3/summary.json).

## Método reproducible

`tests/kernel/run_wine_gui_smoke.py --lifecycle --cycles 2 --memory-audit`
retiene el launcher mientras toma la captura nativa. Durante el arranque
muestra el launcher, señalización de TinyX, creación del objetivo,
actividad de DLL y servicios, y primera superficie. Los marcadores
observados entre dos lecturas pueden quedar agrupados. Obtiene muestras
periódicas con intervalos de cinco segundos más el tiempo de observación.
Luego registra 30 segundos con la ventana abierta, texto y portapapeles,
cierre, reposo posterior y segunda ejecución.

```sh
python3 tests/kernel/run_wine_gui_smoke.py --base "$imagen" --out "$salida" \
  --ram 256 --smp 1 --accel tcg --cpu pentium3 --vga std --disk-bus ide \
  --no-cpu-debug --lifecycle --cycles 2 --memory-audit \
  --kernel-dir build/wine-classic/current-kernel-compact-pool-vfs-bypass \
  --wine-debug 'err+all,trace+loaddll,trace+service'
python3 tests/kernel/wine_memory_report.py --run full="$full" \
  --run classic="$classic" --run core="$core" \
  --image full="$imagen_full" --image classic="$imagen_classic" \
  --image core="$imagen_core" --out comparison.json
```

El mayor valor de las capturas de inicio es un límite inferior al pico.
Las capturas se detienen con QMP y cruzan los PTE de usuario, las listas
del paginador y el bitmap del pool. Para el heap, se enumeran payloads
y cabeceras y se cuentan páginas únicas. Se conserva por separado la
fragmentación externa, la diferencia entre cobertura física y bytes
contables del heap, las reservas virtuales de la vista del paginador y
sus páginas en swap. El contador
global reconstruido suma bytes de heap y marcos asignados del pool.
Una muestra serial cercana puede incluir el proceso temporal de medición
y se conserva con su diferencia. En la serie medida quedó entre 201.372
y 201.440 bytes por encima del contador reconstruido. El total global
de cada captura QMP coincide con la suma de sus partidas, y el contador
de marcos del pool coincide con su bitmap. La reserva fija de arranque e I/O
queda fuera de los dos asignadores. Las vistas por proceso y módulo se
solapan con el desglose y no son partidas adicionales.

Core y Classic se prepararon desde la misma imagen Full para esta
comparación. Se comprobó la igualdad inicial de 1.110 rutas, modos y
contenidos de la unidad C: y del registro. La serie usa mismo kernel,
configuración, fixture y traza. [Identidad del prefijo](evidence/memory-audit-r1/prefix.json).

`tests/kernel/wine_memory_report.py` comprueba la reconciliación, ordena
las contribuciones y conserva cualquier discrepancia con el contador
serial. `--require-stable-module` permite exigir la misma actividad de
los servicios en las muestras de 30 segundos. El control detectó la
ausencia de PlugPlay en la corrida diagnóstica que quedó fuera del A/B.
La consola nativa expone el resumen `meminfo`, etiquetas del
heap con `-k`, cachés con `-c` y vistas por PID con `-p PID`. El modo
detallado por módulo sigue en el perfilador host, sin habilitarlo en el
kernel estándar. La consola de recuperación pasó los cuatro modos,
incluidas las consultas de un PID existente y uno inexistente.
[Prueba de consola](evidence/memory-audit-console-r2/boot.log)
[Capacidad fuera de los asignadores](evidence/memory-audit-console-r3/boot.log).

## Compactación experimental de regiones del paginador

`WINE_PAGER_COMPACT=1` habilita un experimento para reducir el relleno
observado en los metadatos del paginador. Las regiones de hasta 2.040 bytes
comparten marcos del pool de supervisor por clase de tamaño. Al liberar
la última región se devuelve su marco. Las regiones mayores conservan
su asignación contigua. El perfilador cuenta cada marco compartido una
sola vez y registra el subtotal `region_slab_frames`.

La prueba `python3 tests/kernel/test_swap_pager.py` pasó con ambas
configuraciones, incluyendo OOM, presión, swap, copia en fork, reutilización
de un bloque y liberación de todos los marcos de las clases pequeñas.
Se compilaron dos kernels desde el mismo árbol con `WINE_MEMORY_AUDIT=1`
y sólo varía `WINE_PAGER_COMPACT`. El A/B usa la misma imagen Core PIC y
exige los mismos módulos residentes. El valor predeterminado es `0`.
Se congelaron `kernel.bin`, `kernel.elf` y `stage2.bin` por separado
tras cada `make build/kernel.bin build/stage2.bin`. La opción
`wine_memory_report.py --compare-kernels` exige una imagen base idéntica
y permite variar el kernel. [Control](evidence/pager-regions-r1/control-kernel-build.json)
[Compactación](evidence/pager-regions-r1/compact-kernel-build.json).

| Captura a 30 segundos con Core PIC, QEMU a 256 MiB | Control | Regiones compactas |
|---|---:|---:|
| Marcos físicos administrados, MiB | 93,121 | 88,441 |
| Marcos de metadatos de regiones | 2.203 | 1.019 |
| Pico continuo del pool, MiB | 45,969 | 41,012 |
| Marcos del pool sin atribuir | 0 | 0 |

La diferencia estable fue **4,680 MiB**, de los cuales 4,625 MiB
corresponden a los 1.184 marcos de metadatos. Entre launcher y primera
superficie, QEMU registró 39,97 y 39,54 s de CPU, 57,675 y 57,546 MiB de
lectura IDE y 5,004 MiB de escritura en ambos. Otras VMs de la batería
estaban activas durante el ensayo. Los tiempos describen esta pareja.
[Control](evidence/pager-regions-r1/control/frame-owners-stable-30s.json)
[Variante](evidence/pager-regions-r1/compact/frame-owners-stable-30s.json)
[Comparación con cierre normal en ambos](evidence/pager-regions-r1/comparison.json).

La prueba Linux de presión con archivo swap también pasó en QEMU con
32 MiB y dos vCPU. La variante completó 10.737 escrituras, 8.142 lecturas
y 10.111 recuperaciones, con cero errores y cero slots ocupados al cerrar.
[Control](evidence/pager-regions-r1/control-swap32/boot.log)
[Compactación](evidence/pager-regions-r1/compact-swap32/boot.log).

## Cobertura pendiente

El perfilador añade `clean_file_evictions` al diagnóstico del kernel.
Cuenta marcos limpios recuperados por presión y excluye las
liberaciones por cierre de una fuente. `resident_file_source_activity`
enumera las cargas y expulsiones en el ciclo de vida de las fuentes
presentes al capturar. Los contadores globales siguen acumulados desde
el arranque, incluso cuando una fuente se libera. En una captura
estable, varias cargas que excedan el tamaño de la caché residente
pueden indicar recargas. Para medir el coste en disco se necesitan
además los contadores del dispositivo.

A 192 MiB, QEMU TCG Pentium III y Core PIC con el paginador compacto
registraron 86,96 y 86,98 MiB administrados con Notepad abierto. Las
muestras tardías volvieron a 25,25 MiB desde 25,09 MiB al inicio.
Estos valores provienen del fixture de ciclos, que tiene su propio
staging compacto. Comparar su latencia solo con el mismo monitor,
prefijo, kernel y condiciones de host.
[Ciclos a 192 MiB](evidence/resume-2026-11-29/192-pic-compact-monitor-r1/result.json).

En una captura de Core PIC a 192 MiB, tras 30 s, la suma fue de
86,635 MiB administrados y el saldo del pool fue cero. Los marcos
privados del paginador sumaron 23,54 MiB, la caché limpia del paginador
10,95 MiB y el heap etiquetado como procesos 15,38 MiB. Se atribuyeron
7,37 MiB a pilas identificables. Las cargas limpias globales subieron
a 3.895, con cero expulsiones por presión. El contador antiguo de
caché incluía liberaciones por cierre.
[Captura estable](evidence/resume-2026-11-29/192-core-pic-audit-r1/frame-owners-stable-30s.json).

A 160 MiB, la política final mantuvo 2.048 entradas de BFS4 en el
ensayo de Notepad y midió 86,96 y 86,97 MiB con la aplicación abierta.
El candidato de 512 entradas midió 80,99 y 80,97 MiB y requirió
aproximadamente 30 MiB adicionales de lecturas IDE hasta la primera
superficie. El comportamiento final permite reducir la caché en
presión del heap. El ahorro de 6 MiB corresponde al candidato de
tamaño fijo, con su coste de E/S medido.
[Política final](evidence/resume-2026-11-29/160-pic-pressure-cache-r1/result.json)
[Candidato con 512 entradas](evidence/resume-2026-11-29/160-pic-cache-budget-r1/result.json).

El estado de señales y las acciones por grupo comparten pequeños
objetos en marcos de supervisor. En el muestreo a 30 s de Core PIC a
192 MiB, el heap etiquetado como procesos pasó de 15,375 a 13,898 MiB.
Los objetos nuevos ocuparon 28 marcos, equivalentes a 112 KiB.
La memoria global reconstruida pasó de 86,635 a 85,302 MiB y el
saldo del pool quedó en cero. El kernel candidato incluye la nueva
política de recuperación BFS4, que no se activó en esta prueba.
[Control](evidence/resume-2026-11-29/192-core-pic-audit-r1/frame-owners-stable-30s.json)
[Estado de señales compacto](evidence/resume-2026-11-29/192-pic-signal-slab-r1/frame-owners-stable-30s.json).

El kernel experimental de 128 MiB con ese cambio midió 79,191 MiB
estables y 79,547 y 79,543 MiB en las muestras activas de ambos
ciclos. La última muestra de cierre fue 19,169 MiB desde 19,001 MiB
en el inicio. El máximo continuo del pool sigue siendo una métrica
distinta de las muestras de consumo global. Los límites de
arranque, reparto y tareas de ese kernel son de diagnóstico.
[Captura](evidence/resume-2026-11-29/128-pic-signal-slab-diagnostic-r1/frame-owners-stable-30s.json).

- Atribuir el resto del heap sin etiqueta, el relleno de cada asignación
  y los buffers que quedan fuera de las estructuras inspeccionadas. Separar
  servicios que comparten host cuando los haya, y clasificar por respaldo
  los PTE sin ruta del paginador.
- Medir el máximo continuo conjunto y los costes transitorios de `fork`
  y `exec` fuera del paginador. Añadir una serie de diagnóstico
  específico de Wineboot si el prefijo se inicializa por primera vez.
- Extender la validación de PIC al conjunto Win32 clásico.
  Investigar el fallo de inicio e incluir pruebas con prefijo nuevo.
  Comparar las copias privadas de `fork`, el relleno de regiones y la
  caché limpia antes de modificar sus políticas o reducir servicios.
