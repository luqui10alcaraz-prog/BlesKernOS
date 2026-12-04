# Recortes internos de Wine Core y Classic

## Arranque observado en Full

Wine 11.0 del medio original, Notepad, prefijo existente, QEMU TCG Pentium III,
un vCPU y 256 MiB. La traza registró 55 nombres de módulos cargados antes de
la primera superficie. El inventario cruzado contiene 778 nombres de DLL,
ejecutables y drivers. Los eventos de carga usan IDs de hilos de Wine y el
recuento incluye recargas. La traza se tomó para atribución de módulos y
servicios. Su latencia incluye el coste del registro detallado.
[Traza](evidence/full-internal-audit-notepad-256/boot.log)
[Cruce con inventario, imports y reenvíos](evidence/full-internal-audit-notepad-256/modules-forwarders.json).

| Módulo o subsistema | Evidencia de arranque | Decisión para esta ronda |
|---|---|---|
| Bus Bluetooth de Wine | El SCM solicitó su arranque, `winebth.sys` se cargó y el servicio devolvió 1359. El inventario halló 218.513 bytes lógicos de ese nombre y cero importadores estáticos | Omitir su arranque automático y el driver del build reducido |
| COM y RPC | Cinco cargas de `combase.dll`, once de `rpcrt4.dll` y arranque solicitado de RpcSs. El inventario registra 51 y 33 importadores estáticos respectivamente | Conservar |
| PnP y servicios NT | Solicitudes para Winedevice1/2, MountMgr, PlugPlay, EventLog, nsiproxy, NDIS y winebus | Conservar. Winebus también cubre rutas de entrada que requieren pruebas propias |
| Exportación de menús XDG | `winemenubuilder.exe` se carga desde `HKLM\...\RunServices` con `-a -r`. Su implementación genera asociaciones, iconos y lanzadores XDG | Omitir el refresco automático en Core y Classic. Conservar el ejecutable y las llamadas de `shell32` al guardar accesos directos |
| Bluetooth API Win32 y WinRT | Cero cargas de `bluetoothapis.dll` y `windows.devices.bluetooth.dll`. `bluetoothapis.dll` tiene dos importadores estáticos | Conservar API y contratos en esta ronda. Medir enumeración sin el bus |
| D3D12 y Windows.UI.Xaml | Cero cargas de `d3d12.dll` y `windows.ui.xaml.dll`. 279.025 y 117.233 bytes lógicos instalados para esos nombres | Contar el ahorro de almacenamiento por separado. Investigar activación COM/WinRT antes de retirar familias adicionales |
| Media Foundation | `mf`, `mfplat`, `mfreadwrite` y `mfmediaengine` suman 2.284.484 bytes lógicos y carecen de cargas en esta traza. `mfplat` tiene 43 importadores estáticos y `mfreadwrite` tiene 22 | Evaluar el conjunto de dependencias y probar audio, vídeo y juegos clásicos. Un módulo aislado no es un recorte seguro |
| Vulkan | `vulkan-1.dll` y `winevulkan.dll` suman 550.882 bytes lógicos con cero cargas y cero importadores estáticos encontrados. Wine se configuró `--without-vulkan` | Candidato de disco. Verificar referencias dinámicas y el backend OpenGL de WineD3D antes de retirar las DLL |
| .NET, BITS y automatización | `mscoree.dll` y `qmgr.dll` no aparecieron. `ole32.dll`, `oleaut32.dll` y `actxprxy.dll` sí se cargaron | Conservar OLE. Evaluar el impacto de .NET y BITS con instaladores antes de decidir |
| WinHTTP | Cero cargas de `winhttp.dll`. Tiene tres importadores estáticos | Conservar hasta validar aplicaciones que usan esas dependencias |
| Subsistemas presentes en la ruta de texto | Wine cargó `win32u.dll`, `windowscodecs.dll`, `uxtheme.dll`, `wininet.dll`, `sechost.dll` y `wevtsvc.dll` | Conservar los contratos internos tras verificar las cargas. La época de aparición de las API no basta para decidir |

La traza cubre el arranque de Notepad. Una DLL ausente de esta traza puede
cargarse desde un instalador o un juego mediante imports, COM, WinRT o carga
por nombre. Leer el inventario de importadores junto con las trazas de esas
cargas de trabajo antes de recortar otro subsistema.

Al revisar la fuente de Wine 11, `wine.inf.in` registra BITS con `StartType=3`
y liga `qmgr.dll` a `svchost -k netsvcs`. `qmgr.rgs` asocia su AppID a
ese servicio bajo demanda. EventLog usa `StartType=2` y su DLL sí aparece
en la traza. Una poda de BITS puede reducir el disco mientras que el
recorte de EventLog afectaría el arranque observado y requiere comprobar
las API de eventos. `mscoree.dll` tiene reenvíos desde `mscorwks.spec`
en la fuente y entradas en `wine.inf.in`. Conviene evaluar la familia
junta con pruebas de instaladores. `mfplat` es una dependencia del códec
`ir50_32.dll`, utilizado para Indeo, en el inventario instalado.

WineD3D intenta cargar `winevulkan.dll` y `vulkan-1.dll` por nombre en
`adapter_vk.c`; el `.spec` del cargador Vulkan también tiene reenvíos a
WineVulkan. Si se separan, deben tratarse juntos y comprobar la ruta
OpenGL. La traza de Notepad no registra su carga y por sí sola solo
permite contabilizar los bytes instalados.

## Primer cambio de compilación y ejecución

`build-wine.py --profile core` y `--profile classic` aplican el parche 0010.
`wineboot` omite la enumeración del bus raíz Bluetooth en prefijos nuevos o
actualizados. El SCM omite el autoarranque del driver Bluetooth emulado aun
si existe en el prefijo. `--disable-winebth-sys` deshabilita el directorio de
compilación del driver. El parche 0011 retira de `wine.inf` la extracción del
INF desde ese driver. `--profile full`, incluido el valor por defecto,
mantiene el conjunto de parches previo.

Los builds enteros reducidos omiten también D3D12 y los envoltorios
versionados D3DX10/11 en `configure`. Core omite además D3DX9 versionado.
El build de Classic conserva D3DX9. Se sigue el mismo límite de componentes
que ya usa el empaquetador y se comprueba el conjunto `DISABLED_SUBDIRS`
generado por Wine. Quedan disponibles WineD3D, DirectDraw y el resto de
contratos compartidos de gráficos clásicos.

Se compilaron `services.exe.so` y `wineboot.exe.so` en dos árboles desde la
misma fuente verificada. El fixture superpone únicamente esos dos ELF en
copias del mismo Core v2. Se comprobó el cierre de importaciones PE normales
y diferidas, y las dependencias ELF coinciden con las existentes. Las dos
variantes pesan lo mismo entre sí. Ambas tienen 5.234 bytes lógicos menos
que los dos ELF previos, diferencia atribuible al cambio de build común.
La prueba conserva el driver en disco para aislar el efecto del arranque.

El parche 0012 retira del INF el valor de arranque de Wine para el refresco
XDG. Para prefijos existentes, `wineboot` omite el valor `winemenubuilder`
solo si está en `RunServices` y coincide con el comando completo que el INF
escribió en el prefijo de BlesKernOS. Los comandos personalizados y las
llamadas al guardar accesos directos pasan por las rutas existentes. El
launcher nativo de BlesKernOS conserva su manejo de `.lnk`. Se programó una
traza aislada con ambos recortes y una segunda comparación funcional pendiente.

La serie secuencial compara RAM global, ticks invitados por tarea, CPU de
QEMU en el host, E/S del dispositivo virtual y primera superficie. Los
contadores de host se toman en torno a los marcadores de lanzamiento y
primera superficie. La CPU de QEMU incluye el resto del invitado y la
emulación. Los ticks invitados se muestrean y pierden tareas que ya salieron.
Se registra el juego de módulos y el kernel exactos para cada variante.

El build local de solo dos módulos terminó. El configure del host avisó que
faltaba OpenGL de desarrollo i386, por lo que la compilación de un runtime
reducido redistribuible queda pendiente. El fixture usa el resto del runtime
y sus bibliotecas gráficas existentes.

Se resolvió el enlace de configuración de OpenGL con un alias `libGL.so`
hacia la biblioteca i386 existente `libGL.so.1` en un directorio de trabajo.
Con `LIBRARY_PATH` acotado a ese directorio, las configuraciones completas
de Core y Classic detectaron `libGL.so.1`. La configuración de Core omitió
36 módulos y la de Classic 16. La diferencia es D3DX9 versionado.
[Configuraciones comprobadas](evidence/internal-runtime-configure-r1/summary.json).

El control de la primera serie llegó a verificar teclado y portapapeles,
pero la combinación Alt+N dejó abierto el diálogo de descarte. Se conservó
la captura y se agregó un clic de respaldo sobre el botón No del diálogo.
Las muestras de arranque se guardan también aunque falle una etapa posterior.
El candidato Bluetooth pasó teclado, portapapeles y cierre. Su registro
carece del fallo de autoarranque de `winebth`, aunque el driver sigue en el
disco de la prueba. Las muestras con Notepad abierto fueron 138.700.496
bytes en el control y 138.531.316 bytes en el candidato. La diferencia de
169.180 bytes se observó en esta pareja y requiere repetición. El control
incompleto carece de un resultado final con CPU y disco.
[Control](evidence/internal-startup-control-ab-r1/failure.json)
[Candidato](evidence/internal-startup-core-ab-r1/result.json).

La traza con ambos recortes y el prefijo existente confirmó cero cargas de
`winebth.sys` y `winemenubuilder.exe`. El SCM aún leyó la entrada Bluetooth
del prefijo y excluyó ese driver al arrancar. RPCSS, EventLog, PlugPlay,
Winebus, COM y el controlador X11 aparecen en la ruta restante.
[Traza e inventario](evidence/internal-startup-core-audit-r2/modules-forwarders.json).

## Comparación funcional de ambos recortes

Una ejecución por variante, primero el control y luego Core. Cada una usó
QEMU TCG con 256 MiB y un vCPU, el mismo kernel, el mismo launcher, el mismo
compositor y copias del mismo Core v2 con prefijo preinicializado. El control
usó `services.exe.so` y `wineboot.exe.so` compilados con el perfil Full.
Ambas variantes verificaron teclado, portapapeles, descarte y salida 0.

| Muestra | Control | Core con ambos recortes |
|---|---:|---:|
| Primera superficie desde el launcher | 41,410 s | 26,400 s |
| CPU de QEMU desde el lanzamiento observado hasta la primera superficie | 40,54 s | 25,39 s |
| Lecturas IDE virtuales en el mismo tramo | 68,826 MiB | 60,377 MiB |
| Escrituras IDE virtuales en el mismo tramo | 5,558 MiB | 3,060 MiB |
| RAM física global con Notepad abierto | 132,283 MiB | 132,279 MiB |
| RAM física global en la última muestra tras cerrar | 27,001 MiB | 26,970 MiB |
| Bytes lógicos de los dos módulos superpuestos | 470.704 | 470.796 |

Esta pareja mide cambios de arranque y de E/S. La diferencia de RAM abierta
fue de 4.680 bytes. El driver seguía presente en los discos de la prueba,
por lo que el ensayo aísla el arranque de los módulos y la omisión de su uso.
[Comparación, contadores y hashes](evidence/internal-startup-comparison-r2.json).

La repetición en orden inverso usó las mismas imágenes, kernel y fixtures.
Las dos variantes pasaron teclado, portapapeles y cierre. Una VM descartable
del instalador tuvo actividad durante esta ronda, por lo que la comparación
de tiempos incluye posible contención de host y almacenamiento.

| Muestra | Control O2 | Core O2 |
|---|---:|---:|
| Primera superficie | 40,220 s | 32,440 s |
| CPU de QEMU hasta primera superficie desde la marca de lanzamiento | 37,66 s | 30,44 s |
| Lecturas IDE virtuales en ese tramo | 69,711 MiB | 57,488 MiB |
| Escrituras IDE virtuales en ese tramo | 5,622 MiB | 4,968 MiB |
| RAM física global con Notepad abierto | 132,287 MiB | 132,298 MiB |
| RAM física global en la última muestra tras cerrar | 27,029 MiB | 26,970 MiB |

Ambos órdenes registraron menos E/S y CPU de QEMU con los recortes. La
RAM activa cambió entre −4.680 y +11.476 bytes frente al control. Para
Notepad, la evidencia apunta a trabajo de arranque evitado y una RAM
activa prácticamente igual en estas muestras.
[Orden inverso, contadores y hashes](evidence/internal-startup-comparison-r3.json).

## Dos módulos de arranque con optimización por tamaño

`build-wine.py --profile core --optimization Os --startup-modules-only`
recompiló `services` y `wineboot` para Pentium III. El staging comprobó
imports y reenvíos PE y dependencias ELF iguales a los de la base. En
`O2` los dos módulos miden 470.796 bytes. En `Os` miden 450.640 bytes.

Notepad pasó el ciclo funcional con ambas variantes. La primera superficie
observada fue a 32,440 s con `O2` y 30,890 s con `Os`. La CPU de QEMU fue
30,44 y 29,06 s, y la RAM activa muestreada difirió 40.660 bytes. Durante
ambas pruebas hubo actividad de otra VM. Se mantiene `O2` como valor
predeterminado y queda pendiente la comparación aislada.
[Mediciones O2 y Os](evidence/internal-startup-optimization-r1.json).

El inventario instalado con reenvíos registró 1.647 entradas de exportación
reenviada en 20 archivos, sin errores de lectura de binarios. La comprobación
del cierre estático con ese inventario volvió a aprobar las selecciones Core
y Classic. [Inventario](evidence/installed-export-forwarders-r1.json).

## Core compilado e instalado en una imagen

La compilación integral de Core instaló 783 módulos en `i386-windows`.
El verificador de staging confirmó la ausencia de los 36 módulos excluidos
en el paquete compilado y conservó el cierre de importaciones estáticas,
diferidas y reenviadas. La imagen usa el launcher, TinyX y las bibliotecas
específicas de BlesKernOS, junto con el nuevo árbol Wine y las dependencias
del paquete. Se verificaron los hashes del paquete, el estado limpio de BFS4
y el hash inalterado de la imagen usada como base.

`/OPT/WINE` bajó de 262.532.508 bytes lógicos en Core v2 a 262.346.102 en
el Core compilado. Esta diferencia de 186.406 bytes incluye el cambio de
build. El disco ATA sigue midiendo 805.306.368 bytes de capacidad y el nuevo
paquete comprimido mide 80.492.642 bytes.
[Identidad del medio](evidence/internal-built-core-r1/image-artifacts.json)
[Comparación de almacenamiento](evidence/internal-built-core-r1/storage.json).

Con el prefijo existente, el runtime compilado pasó Notepad en TCG a
256 MiB. Teclado, portapapeles y descarte quedaron comprobados y la
aplicación salió con código 0. La primera superficie fue a 28,190 s.
El resultado contiene la memoria muestreada y los contadores de arranque.
[Prueba con el prefijo existente](evidence/internal-built-core-existing-r1/result.json).

La copia sin unidad C: ni registro pasó el mismo ciclo a 512 MiB. El
launcher ejecutó `wineboot --init`, registró salida 0 y creó su marcador
de prefijo listo. Desde TinyX listo hasta prefijo listo pasaron 227,430 s
de reloj del launcher. La primera superficie de Notepad fue a 247,850 s.
El aviso de SetupAPI para `wineusb.inf` apareció durante la instalación,
que completó el registro y el ciclo de la aplicación. Esta medición cubre
la instalación inicial del prefijo y usa más RAM que el ensayo existente.
[Prueba desde una unidad C: vacía](evidence/internal-built-core-fresh-r1/result.json).

El fixture Win32 de OLE verificó la creación de `CLSID_ShellLink` mediante
COM, el guardado y la reapertura de un `.lnk` por `IPersistFile`, y la
igualdad de la ruta a Notepad y los argumentos recuperados. Full y el
Core compilado pasaron a 256 MiB con mismo kernel y el mismo ejecutable
de prueba. El resultado cubre la persistencia del acceso directo por
COM, que permanece disponible tras omitir el refresco XDG de arranque.
[Control Full](evidence/classic-link-full-r1/result.json)
[Core compilado](evidence/classic-link-core-r1/result.json).

## Classic compilado e instalado en una imagen

Classic generó un paquete comprimido de 86.812.195 bytes. El árbol
`/OPT/WINE` de la imagen ATA contiene 280.996.938 bytes lógicos.
El staging comprobó la ausencia de los 16 módulos excluidos y conserva
las 20 DLL versionadas de D3DX9. El kernel y la auditoría de imports
coinciden con los de la ronda Core. Las cifras son de almacenamiento.
[Manifiesto de compilación](evidence/internal-built-classic-r1/build-manifest.json)
[Inventario de la imagen](evidence/internal-built-classic-r1/image-artifacts.json).

Classic completó dos ciclos de Notepad a 256 MiB desde un prefijo
existente. Ambos pasaron teclado, portapapeles, descarte y salida 0.
La RAM física global muestreada pasó de 26,814 MiB a 132,572 y 132,490 MiB
con la aplicación abierta y volvió a 26,974 y 26,978 MiB tras cerrar.
Las primeras superficies llegaron a 63,620 y 67,220 s. El primer ciclo
coincidió en parte con otro invitado TCG, así que estos tiempos documentan
la ejecución funcional. [Dos ciclos](evidence/internal-built-classic-existing-r1/result.json).

La repetición desde una unidad C: vacía con 512 MiB completó `wineboot`,
Notepad y todas las muestras del ciclo. La primera superficie llegó a
365,610 s. Incluye la instalación inicial del prefijo y coincidió con
actividad de disco de otra VM.
[C: vacía](evidence/internal-built-classic-fresh-r2/result.json).

Los destinos `make wine-profile-built-core` y
`make wine-profile-built-classic` instalan un paquete compilado en una copia
ATA. `WINE_PROFILE_PACKAGE` apunta al directorio generado por `package-wine.py`
y `WINE_PROFILE_SOURCE` a la imagen ATA base. El destino comprueba que el
paquete corresponde al perfil solicitado. `WINE_PROFILE_OUT` y
`WINE_PROFILE_KERNEL_DIR` seleccionan la salida y el kernel de prueba.
`SOURCE_DATE_EPOCH` fija el timestamp de las entradas BFS4 escritas; la
misma base, paquete, kernel y fecha permiten reproducir la imagen.
Dos ejecuciones de Classic desde Make y desde el script directo obtuvieron
el mismo SHA-256 de disco completo y el mismo manifiesto.
[Prueba de staging reproducible](evidence/internal-built-classic-r1/reproducibility.json).

## EventLog bajo demanda

En Wine 11, `wevtsvc` registra el manejador del servicio EventLog y queda
esperando una orden del SCM. `OpenEventLogW` y `RegisterEventSourceW` en
`advapi32/eventlog.c` usan un handle de compatibilidad local. Esta ruta
permite ensayar el inicio bajo demanda conservando el binario, la entrada
del servicio y sus API clásicas.

La variante de prueba cambia un solo byte de `system.reg` en una copia
de Core compilado. `Start` pasa de 2 a 3 en la entrada stock EventLog,
que usa `svchost -k LocalServiceNetworkRestricted`. Se ejecuta el ciclo
de Notepad sobre original y variante para medir memoria residente. El
fixture `classic-eventlog.c` comprueba que puede llamar a las API Win32
de eventos con el servicio detenido y arrancarlo mediante el SCM.
[Artefacto de prueba](evidence/internal-eventlog-demand-core-r1/artifacts.json).

El probe confirmó `SERVICE_STOPPED` al comenzar. `OpenEventLogA`,
`RegisterEventSourceA`, `ReportEventA` y el cierre de handles pasaron con
el servicio detenido. `StartServiceA` lo llevó a `SERVICE_RUNNING` y el
probe salió con código 0. Se comprobó la API local y el ciclo del servicio.
[Prueba de EventLog](evidence/internal-eventlog-probe-core-r1/result.json).

Los dos ciclos de Notepad pasaron. La variante bajo demanda usó
6.143.392 bytes menos de RAM física global con la ventana abierta
(5,86 MiB). La muestra tuvo un proceso y cuatro hilos menos. En reposo
después del cierre la diferencia fue 4.144 bytes. Se trata de una pareja
TCG con actividad de otra VM en el host.
[A/B de EventLog](evidence/internal-eventlog-comparison-r1.json).

El selector `--eventlog-demand` aplica el parche 0013 únicamente cuando
se construye Core o Classic con el `wine.inf` correspondiente. Las cuatro
entradas INF dejan de pedir el inicio inmediato y usan
`SPSVCINST_NOCLOBBER_STARTTYPE`. Un prefijo nuevo registra `StartType=3`;
un prefijo existente conserva su configuración de inicio. Se generó el INF
desde la configuración de Core y se comprobó byte a byte que difiere
solo en la política EventLog. Desde C: vacía, `wineboot` creó el prefijo
y el probe comprobó el estado detenido y las API de eventos. Falló
`StartServiceA` y el PE salió con código 1. La opción sigue experimental.
La repetición agrega el código Win32 y la traza de SCM y conserva el
prefijo descartable para inspeccionarlo tras el ensayo.
[Identidad del INF](evidence/internal-eventlog-compiled-fresh-r1/artifacts.json)
[Resultado con C: vacía](evidence/internal-eventlog-compiled-fresh-r1/result.json).

La traza del segundo ensayo devolvió `1055`
(`ERROR_SERVICE_DATABASE_LOCKED`). En Wine 11.0, `svcctl_StartServiceW`
espera hasta 3.000 ms por el bloqueo que el SCM usa durante el
autoarranque. El probe registra el primer 1055 y reintenta solo ese
error con un presupuesto de 60 s de espera entre llamadas. Con el
mismo INF y una unidad C: vacía a 512 MiB, volvió a observar el estado
detenido, recibió 1055, consiguió iniciar EventLog tras el autoarranque
y comprobó `SERVICE_RUNNING` y código de salida 0.
[Traza y resultado](evidence/resume-2026-11-29/eventlog-fresh-retry-verified/result.json).

La traza identifica `OpenEventLogA`, `RegisterEventSourceA` y
`ReportEventA` como implementaciones stub de Wine 11.0. Su valor de
retorno permite verificar el comportamiento de compatibilidad.
En un prefijo existente a 256 MiB, un probe separado comprobó la
transición a `SERVICE_STOPPED` y el reinicio a `SERVICE_RUNNING`.
Quedan pendientes la persistencia de eventos y la cobertura de más
prefijos y aplicaciones. EventLog bajo demanda sigue siendo una
opción experimental. [Ciclo del servicio](evidence/resume-2026-11-29/eventlog-cycle-existing/result.json).
