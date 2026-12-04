# Rendimiento de Wine 11 para aplicaciones clásicas

## Referencia y criterio

Usar QEMU TCG, Pentium III, una vCPU, 192 MiB, IDE y VGA std para la
comparación principal. El control es la imagen ATA Full PIC remapeada
`build/wine-physical-2026-11-30/pathmap-fullpic-stage/test.img`, SHA-256
`4d35dc5a374f1b12aced51412a06be8dd6c61d82b6da21b9451888bbf0d40537`.
El archivo `pathmap-fullpic-package-with-build-metadata.tar.gz` del mismo
directorio permite recuperar el paquete. Los experimentos usan copias de la
imagen y overlays de QEMU. El prefijo de referencia ya está inicializado.

Registrar por separado el primer marco que publica el launcher, la
publicación del área cliente de la aplicación objetivo y el primer glifo
observado después de inyectar una tecla. Exigir portapapeles y cierre normal
en cada corrida funcional. Los tiempos del glifo incluyen la observación QMP.
La medición previa del primer glifo incluye al menos 700 ms de espera del
inyector y se compara solo dentro de su propia serie. Las trazas de diagnóstico
se ejecutan aparte. El objetivo de apertura funcional es <10 s y luego <5 s.

## Primera serie en Pentium III a 192 MiB

Se mantuvo el kernel congelado `kernel-usb-partial-after`. En el candidato se
superpusieron únicamente dos binarios de arranque del perfil Core, compilados
anteriormente. Omiten el autoarranque de `winebth` y el refresco XDG predeterminado.
La imagen candidata tiene SHA-256
`ff258ac00235b9121d3cdf938bff60a6f45fea26ca67a630c262e5bbc04ed07a`.
El staging verificó imports, dependencias ELF, reenvíos PE y BFS4.

| Corrida | Primer marco del invitado | Primer glifo observado por el host | Resultado |
| --- | ---: | ---: | --- |
| Full PIC 1 | 32,85 s | 37,39 s | Notepad, teclado, portapapeles, cierre 0 |
| Core con dos módulos 1 | 21,38 s | 25,82 s | Notepad, teclado, portapapeles, cierre 0. Futex inesperado después de abrir |
| Core con dos módulos 2 | 21,70 s, consola del depurador | — | `services.exe` abortó durante la carga |
| Full PIC 2 | 28,25 s | 32,75 s | Notepad, teclado, portapapeles, cierre 0 |

La diferencia de la corrida funcional del candidato frente a los dos controles
queda entre 6,87 y 11,47 s en el marco. Hace falta repetir el resultado después
de corregir la falla de sincronización. TinyX, prefijo, tema e inicio del
proceso ocuparon menos de 0,7 s en estas cuatro corridas. El tiempo principal
está después de crear el proceso Wine.

La falla de `services.exe` siguió a un `ETIMEDOUT` devuelto a una espera futex
sin plazo. La prueba host simula una interrupción anidada y comprueba el slot
de retorno original, incluso al despertar por señal. La prueba falla con el
código previo y pasa con el cambio que escribe ese slot y conserva las
interrupciones locales enmascaradas hasta el cambio voluntario de contexto.

Con el cambio de traspaso, dos arranques del mismo candidato de dos módulos
pasaron Notepad, teclado, portapapeles y cierre, con marcos a 25,85 y 25,73 s.
Los dos controles de esa serie también pasaron, a 25,04 y 38,20 s. Hubo
compilaciones concurrentes y dispersión del control. La serie verifica
funcionalidad y deja abierta la comparación de velocidad del cambio de futex.

Una de esas ejecuciones todavía registró retornos inesperados de futex
después de cerrar Notepad. El probe `futex-exit-group.c` reprodujo el defecto
de forma controlada: un hilo bloqueado regresó a espacio de usuario con
`ETIMEDOUT` cuando otro hilo ejecutó `exit_group(37)`. El segundo cambio
dirige los hilos del grupo a la salida desde el retorno a usuario, donde
pueden completar la limpieza de mutexes robustos y `clear_child_tid`.
Con ese cambio, el probe pasó en TCG Pentium III, 192 MiB y una vCPU.
También pasaron las pruebas invitadas de espera, vencimiento, señales,
mapeos y un estrés con 144.000 operaciones protegidas por mutex. La serie
de Notepad con este segundo kernel aún está pendiente.

## Auditoría de componentes

La inspección cruzó imports obligatorios, diferidos y reenvíos de Full PIC
con los Makefiles de Wine 11 y la traza de Notepad del candidato de arranque
documentada en [la auditoría previa](INTERNAL_RUNTIME.md).

| Componente | Evidencia y decisión |
| --- | --- |
| WineD3D, D3D8, D3D9, DirectDraw, OpenGL | DirectDraw, D3D8 y D3D9 importan WineD3D. Se conserva el backend compartido y la ruta GDI. |
| D3D10, D3D11, DXGI | El grupo de dependencias incluye D3D10Core y Direct2D. D3D10, D3D11 y los clientes modernos importan DXGI. No se observaron cargas de estos módulos en la traza de Notepad. Se necesita verificar el cierre del grupo y las aplicaciones clásicas que comparten bibliotecas de gráficos. |
| D3D12 y D3DX 10/11 | Excluidos por la configuración Classic compilada. Conservar D3DX9 versionado en Classic. |
| Vulkan y DXVK | Build Wine configurado con `--without-vulkan`. La rama XRandR sin Vulkan devuelve falta de soporte y continúa por la ruta de pantalla existente. El PE residual de Vulkan requiere revisar `wine.inf` y activación antes de excluirlo del paquete. |
| WinRT | Separar contratos y módulos específicos. USER32 importa COMBase de forma diferida y OLE32 lo importa directamente. Mantener COMBase, RPCRT4 y RpcSs. |
| Bluetooth | Classic excluye el driver `winebth.sys` y su arranque. Las API Win32 de Bluetooth tienen importadores CPL que requieren revisión aparte. Mantener WineBus y el stack de entrada para las siguientes pruebas. |
| XDG | Classic omite el refresco automático stock. Conservar el ejecutable y la ruta OLE/Shell de creación de accesos directos. |
| Media Foundation | MFPlat tiene consumidores DMO y de códecs junto con los WinRT. Conservar DirectShow/Quartz, VFW, ACM, WinMM y DirectSound mientras se revisa cada códec. |
| SCM y EventLog | Mantener el ciclo del SCM y los servicios de disco, red y Plug and Play. EventLog bajo demanda tiene una prueba previa de API y servicio, con arranque y compatibilidad todavía por repetir a 192 MiB. |

El build de diagnóstico `--startup-modules-only --startup-timings` habilita
`WINEDEBUG=err+all,+timestamp,+wine_startup` para acotar cada paso de Wineboot,
la inicialización del SCM, cada servicio automático y cada solicitud de arranque
bloqueada. Esta traza no es un benchmark.

## RpcSs y bloqueo de arranque del SCM

En la traza con marcadores de Full PIC, el SCM tardó 2,31 s entre la entrada
y la carga del registro. El lote automático duró 13,94 s después de la selección
de servicios. Dentro de él, MountMgr, PlugPlay, WineBus y Bluetooth consumieron
5,07, 2,68, 2,32 y 1,80 s respectivamente, incluida la contención con tareas
simultáneas. Wineboot pasó 2,13 s entre el inicio de KnownDLLs y WinINet.
La comprobación de WinINet ocupó 0,23 s y conserva la creación de ProxyEnable
para programas antiguos que consultan el registro directamente. La instalación
por INF no se ejecutó en este prefijo.

La primera solicitud de RpcSs empezó durante PlugPlay y devolvió
`ERROR_SERVICE_DATABASE_LOCKED` durante WineBus, 5,33 s después. Otra
solicitud después de liberar el bloqueo arrancó RpcSs y devolvió 0.
En el código de control, el plazo nominal de 3 s se descuenta en pasos de
10 ms alrededor de hasta 299 llamadas a `Sleep(10)`. Si una llamada tarda
más de un tick en volver a ejecutarse, el plazo transcurrido se alarga.

El candidato `--scm-blocking-wait` usa un semáforo binario en lugar del
sondeo. Conserva la exclusión alrededor del mismo lote, la cola de servicios
diferidos y el plazo de la solicitud RPC. La opción está disponible para
comparar los dos módulos de arranque sobre una copia. El perfil Full PIC
de referencia no activa la opción. La prueba COM `classic-rpcss.c` registra,
recupera y revoca un objeto en la tabla de objetos en ejecución.

Con el semáforo, la traza registró 3,01 s entre solicitar RpcSs y recibir
el rechazo por bloqueo. Después, otra solicitud completó el inicio.
Las cuatro corridas principales de esta prueba pasaron Notepad, teclado,
portapapeles y cierre 0 en TCG Pentium III, 192 MiB, IDE y VGA std.

| Orden | Variante | Primer marco | Área cliente publicada observada | Primer glifo observado | CPU de QEMU hasta el marco |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1 | Sondeo original | 50,34 s | 51,80 s | 52,35 s | 49,76 s |
| 2 | Semáforo | 33,01 s | 33,95 s | 34,58 s | 32,95 s |
| 3 | Semáforo | 30,27 s | 31,25 s | 31,83 s | 30,16 s |
| 4 | Sondeo original | 35,45 s | 36,67 s | 37,08 s | 35,40 s |

La primera corrida del control se solapó con un invitado de diagnóstico
y compilaciones. Conservarla como evidencia funcional. En el orden
inverso, el semáforo redujo el tiempo del marco en 5,18 s y la CPU de QEMU
en 5,24 s. La confirmación de velocidad requiere repeticiones sin carga
concurrente y una prueba COM con cada variante.

La prueba COM pasó con ambas variantes a 192 MiB. El registro incluye el
marcador de la tabla de objetos en ejecución, salida 0 del ejecutable y
limpieza normal del launcher. El rechazo inicial bajo contención todavía
puede aparecer. El semáforo conserva ese comportamiento y acota la espera.

El ensayo de EIP de Full PIC registró 52 muestras alrededor del arranque,
28 en kernel y 24 en usuario. El kernel mostró muestras dispersas en
planificador, paginador, VFS y ATA. Sirve para elegir áreas de diagnóstico
sin atribuir porcentajes de CPU a cada función.

## Candidatos de Classic

`--legacy-graphics` prueba el cierre de Direct2D, D3D10, D3D10.1,
D3D10Core, D3D11 y DXGI en compilación. El staging exige que los binarios
excluidos no aparezcan en el paquete y que ningún módulo instalado los
importe o reenvíe estáticamente. El build de referencia mantiene D3D8/9,
DirectDraw y la biblioteca compartida WineD3D. La auditoría de código
también encontró que D3D10Core carga D3D11 por nombre, una dependencia
que el parser de imports por sí solo no detecta.

`--server-reuse` ensaya 60 s de inactividad antes del cierre de
`wineserver` y sus servicios en Classic o Core. El control usa los 3 s de
Wine 11. Con `--wineserver-only` se compiló el candidato y se superpuso
un solo ELF en una copia con los recortes de arranque. La copia conserva
el mismo nombre, arquitectura i386, dependencias ELF y tamaño del binario
instalado. Medir la primera apertura y la reapertura en el mismo invitado.
El segundo arranque debe demostrar si realmente se reutilizan procesos.

El prefijo de prueba preinicializado contiene `disable` en
`/WINEGATE/prefix/.update-timestamp`. Las comparaciones de sesión conservan
ese estado. La instalación por INF sobre un prefijo nuevo necesita su propia
prueba.

Las dos compilaciones Classic PIC se empaquetaron e instalaron en copias
BFS4 limpias. Los tamaños lógicos instalados en `/OPT/WINE` fueron
277.734.330 bytes para Classic y 274.968.644 bytes para la variante que
excluye los seis módulos gráficos adicionales. El tamaño mide el árbol
instalado y no establece un cambio de velocidad.

La comparación de gráficos en orden Classic, recorte, recorte, Classic
registró marcos a 21,06, 21,20, 21,64 y 21,14 s. Los cuatro ciclos pasaron
teclado y portapapeles. El recorte conserva WordPad, DirectInput 5 y
DirectDraw en las sondas descritas. Ambos perfiles tuvieron la misma falla
`no-adapter` de Direct3D 9 en VGA std. La exclusión queda disponible para
ensayos de compatibilidad. Esta serie no muestra una mejora reproducible
del tiempo de apertura.

Classic PIC pasó dos corridas de Notepad a 192 MiB. Registró marcos a
19,84 y 18,82 s y primer glifo observado a 21,17 y 20,06 s. Ambas corridas
verificaron edición, portapapeles y salida 0. Se usó el kernel con el
traspaso de futex corregido, anterior a la corrección de `exit_group`.
En la segunda corrida hubo avisos de futex durante el cierre de servicios.

La batería de Classic PIC, con el mismo kernel a 192 MiB, confirmó
WordPad con RTF, con edición, guardado y reapertura del texto en negrita.
DirectInput 5 abrió y consultó teclado y ratón. DirectDraw verificó
65.536 píxeles de una copia, superficie primaria, clipper, BltFast,
color key y una paleta de 8 bits. El probe Direct3D 9 salió con código
1 y el marcador `no-adapter` con VGA std.

Los resultados crudos de esta ronda están en
`/home/lucas/bk-wine-speed-20261202/`. Las carpetas
`control-r*` y `candidate-r*` corresponden a la primera comparación.
`exit-group-control` y `exit-group-candidate` contienen la regresión
determinista de cierre. `scm-*`, `rpcss-*` y `classic-pic-*`
contienen la comparación de sincronización, sus sondas y el perfil compilado.

## Reapertura con wineserver activo

Con el kernel que corrige `exit_group`, las dos corridas con 60 s
conservaron el PID de wineserver al cerrar y volver a abrir. TinyX volvió
a arrancar para la ventana nueva. Los cuatro invitados pasaron dos
ciclos de teclado, portapapeles y cierre. El segundo par también midió
desde el envío de F7 al primer glifo observado.

| Orden | Retención | Primer marco en frío | Primer marco en reapertura | F7 al glifo en reapertura | PID de wineserver |
| ---: | ---: | ---: | ---: | ---: | --- |
| 1 | 3 s | 25,84 s | 27,02 s | — | 20 → 103 |
| 2 | 60 s | 22,65 s | 6,67 s | — | 20 → 20 |
| 3 | 60 s | 20,15 s | 6,06 s | 7,30 s | 20 → 20 |
| 4 | 3 s | 19,43 s | 22,59 s | 23,80 s | 20 → 103 |

El otro indicador de reapertura del runner empieza antes de enfocar el
monitor nativo e incluye varios segundos de automatización adicional.

El binario de wineserver fue el único archivo superpuesto en esta
comparación sobre el candidato de dos módulos. Se conserva el indicador
experimental `--server-reuse` en Classic/Core. Su efecto es la reapertura
dentro del intervalo de retención. Falta medir el vencimiento normal del
intervalo, el coste en reposo y las aplicaciones adicionales.

La combinación del paquete Classic PIC compilado con el mismo wineserver
de 60 s pasó dos ciclos en `classic-pic-reuse-verified`. El primer glifo
se observó a 21,18 s en frío. En la reapertura, el marco llegó a 5,97 s
y el primer glifo a 6,84 s desde F7. El PID de wineserver fue 20 en ambos
ciclos y se verificaron portapapeles y cierre con código 0.

## Classic PIC frente a Full PIC con el mismo kernel

La comparación en frío mantuvo hashes idénticos de kernel, Stage 2, Vision,
launcher y fixtures. El kernel incluyó ambas correcciones de futex. Los
cuatro invitados pasaron escritura en Notepad, portapapeles y cierre.

| Orden | Runtime | Marco | Publicación observada | Primer glifo observado | CPU de QEMU hasta el marco |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1 | Full PIC | 25,70 s | 26,71 s | 26,98 s | 25,42 s |
| 2 | Classic PIC | 20,20 s | 20,99 s | 21,40 s | 20,08 s |
| 3 | Classic PIC | 20,61 s | 21,27 s | 21,62 s | 20,34 s |
| 4 | Full PIC | 29,12 s | 29,93 s | 30,51 s | 28,59 s |

Las lecturas del IDE virtual descendieron de 76,96 a 64,92 MiB en el
primer orden y de 78,16 a 65,61 MiB en el inverso. El resultado acredita
la mejora del perfil completo en esta carga. Las etapas del cargador
tienen pruebas posteriores pendientes para atribuir el ahorro por módulo.
El segundo control todavía registró un diagnóstico de futex durante la
limpieza, con EAX 64. La aplicación salió con código 0 y el origen del
aviso queda abierto. Los archivos de las cuatro corridas se identifican
con `cold-*-final-r*`.

## Latencia de teclado con Notepad abierto

Una sesión por perfil y doce pulsaciones por sesión, con el mismo
kernel, TCG, Pentium III, 192 MiB e IDE. El cronómetro de host parte
del envío de la tecla y termina cuando cambia el glifo en la memoria
de vídeo mostrada. La lectura incluye la observación QMP.

| Perfil | Mediana al glifo | Máximo de 12 muestras | Mediana de captura |
| --- | ---: | ---: | ---: |
| Full PIC | 188,2 ms | 212,6 ms | 3,46 ms |
| Classic PIC | 196,5 ms | 1.050,2 ms | 3,43 ms |

En la muestra Classic de 1.050,2 ms, la cola nativa observó la entrada
a 12,6 ms, TinyX la consumió a 23,8 ms y el stream de la ventana cambió
a 979,0 ms. El intervalo medido antes de la publicación incluye Wine,
el procesamiento X y la captura de la superficie. Medir esos tres pasos
por separado antes de atribuir la demora. Esta muestra de teclado queda
pendiente de repetición antes de afirmar una regresión de latencia.
Los artefactos están en `latency-fullpic-fixed` y `latency-classic-fixed`.

Una repetición de 24 pulsaciones en Classic PIC registró una mediana de
178,0 ms, p95 de 216,9 ms y un máximo de 1.552,7 ms. TinyX consumió la
pulsación más lenta a los 23,8 ms y el stream cambió a los 1.534,4 ms.
Había compilaciones en curso y la serie sirve para reproducir la demora.

Una sesión aparte añadió marcas de reloj del invitado y las trazas de
Wine `key` y `edit`. En dos pulsaciones lentas, TinyX consumió la tecla
en 25–27 ms de host. Wine recibió una a unos 30 ms del reloj del invitado
y empezó a pintar a 360 ms. En la otra Wine recibió la tecla hacia 760 ms
y empezó a pintar a 920 ms. Los máximos de entrega al glifo fueron de
3.035 y 1.047 ms de host, respectivamente. Los relojes del host y el
invitado tienen bases distintas. Estos casos muestran demoras en más de
una etapa, con coste adicional de la traza serial. Los datos están en
`classic-input-repeat-r1` y `classic-input-trace-r1`.

## Consultas de registro y arranque de servicios en Classic PIC

Se comparó Services con y sin una lectura inicial de 512 bytes para los
valores de texto del registro. Las consultas cortas podían evitar el
intercambio previo que obtiene el tamaño. El control y el candidato
tenían el mismo WineBoot y partían de la misma imagen Classic PIC. Los
cuatro invitados pasaron escritura, portapapeles y salida 0.

| Orden | Services | Marco | Primer glifo observado | CPU de QEMU hasta el marco |
| ---: | --- | ---: | ---: | ---: |
| 1 | Control | 21,20 s | 22,53 s | 20,98 s |
| 2 | Lectura corta | 21,54 s | 22,65 s | 21,01 s |
| 3 | Lectura corta | 20,46 s | 21,72 s | 20,32 s |
| 4 | Control | 19,88 s | 21,06 s | 19,67 s |

Se descartó el cambio. Las dos parejas favorecieron al control en
el marco, el primer glifo y la CPU de QEMU. El segundo control registró
el aviso de futex durante la limpieza después de salir con código 0.
La sonda COM del candidato pudo registrar, recuperar y revocar un objeto
vía RpcSs. También mostró el aviso durante la limpieza.

Las trazas de diagnóstico en invitados separados pusieron la carga del
registro del SCM en 0,32 s para el control y 0,29 s para el candidato.
La selección de servicios tomó 0,06 s en ambos. El arranque secuencial de
los seis servicios tomó 5,75 y 6,07 s. El control dedicó 1,35 s a MountMgr,
1,60 s a PlugPlay, 0,86 s a EventLog y 1,34 s a WineBus. También midió
1,86 s entre la comprobación de prefijo y el comienzo de KnownDLLs,
intervalo que incluye el entorno volátil, y 1,41 s construyendo KnownDLLs.
RpcSs se inició bajo demanda en 1,07 s. MountMgr, PlugPlay, WineBus y
KnownDLLs requieren cobertura específica por sus funciones de montaje,
dispositivos y resolución de DLL. Los artefactos se llaman
`classic-registry-{control,candidate}-r*` y
`classic-{timing,registry}-trace-r1`.

### EventLog bajo demanda

Otra comparación cambió únicamente el DWORD de inicio de EventLog en el
prefijo existente. Se mantuvieron WineBoot, Services y el kernel. Los
cuatro ciclos completaron teclado, portapapeles y salida 0.

| Orden | EventLog | Marco | Primer glifo observado | CPU de QEMU hasta el marco |
| ---: | --- | ---: | ---: | ---: |
| 1 | Automático | 19,65 s | 20,89 s | 19,43 s |
| 2 | Bajo demanda | 18,67 s | 20,03 s | 18,60 s |
| 3 | Bajo demanda | 18,39 s | 19,75 s | 18,08 s |
| 4 | Automático | 18,48 s | 19,54 s | 18,23 s |

El marco y la CPU mejoraron en los dos pares. La mejora del primer
glifo fue de 0,85 s en el primer par y el segundo fue 0,21 s más
lento. En la sonda Win32, EventLog comenzó detenido. Las llamadas
antiguas devolvieron éxito y el SCM pudo iniciar, detener y volver a
arrancar el servicio. El ejecutable terminó con código 0.

El ajuste queda disponible como opción. `--eventlog-demand` en
`build-wine.py` modifica el INF para prefijos nuevos;
`classic-stage-built-runtime.py --eventlog-demand` lo aplica al
control activo de una copia Classic o Core con prefijo existente.
El staging cambia el arranque automático y respeta servicios ya
configurados con otro modo. La prueba del editor reprodujo exactamente
el registro del candidato de la serie. Los resultados están en
`classic-eventlog-{control,candidate}-r*` y `classic-eventlog-probe`.

## Coste del kernel en la ruta de apertura

El perfilador W3 necesitó contadores compactos para caber antes de la
pila de arranque. La variante conserva el contador de llamadas, bytes y
ciclos por categoría. El invitado de diagnóstico publicó Notepad a
22,08 s y registró 744.729 llamadas a `pager_pin`, 42.087 operaciones
internas de lectura IPC, 36.759 esperas IPC y 29.198 llamadas
`clock_gettime64` entre la solicitud de apertura y la publicación.
`pager_pin` acumuló el equivalente a 8,29 s en su ámbito instrumentado.
Los ámbitos pueden incluir espera, preempción y otras operaciones.
Sus duraciones se superponen y el número de llamadas orienta la
selección del siguiente candidato. El invitado de diagnóstico y los
contadores detallados están en `classic-w3-r1`.

El candidato del paginador reutilizó la búsqueda ya validada cuando el
buffer ocupaba una sola página. El control reconstruido coincidió por
SHA-256 con el kernel de referencia. La prueba de host confirmó una
sola búsqueda en ese caso y verificó permisos, copy-on-write y balance
de pins. Los cuatro ciclos de Notepad completaron la prueba funcional.

| Orden | Ruta del paginador | Marco | Primer glifo observado | CPU de QEMU hasta el marco |
| ---: | --- | ---: | ---: | ---: |
| 1 | Control | 18,98 s | 20,03 s | 18,77 s |
| 2 | Una búsqueda | 19,54 s | 20,67 s | 19,34 s |
| 3 | Una búsqueda | 19,41 s | 20,42 s | 18,95 s |
| 4 | Control | 19,92 s | 21,22 s | 19,47 s |

El orden de las corridas cambió el signo del resultado y las medias
del marco quedaron a 25 ms. Se retiró el cambio del paginador. Los
datos en `classic-pager-{control,candidate}-r*` acotan el ahorro de
esa búsqueda para Notepad y dejan abierta la reducción del volumen
de llamadas y del trabajo IPC.

## Separación de las etapas del cargador

`--loader-timings` añade marcas de diagnóstico opcionales a ntdll. Se
compiló el módulo de 32 bits y se instaló en copias Classic PIC con
la misma clase ELF, las mismas dependencias y la misma ruta dinámica.

Notepad esperó a WineBoot durante 11,37 y 11,02 s en las dos trazas.
Las dos lecturas del entorno del registro sumaron entre 0,12 y 0,14 s.
Desde el fin de la segunda lectura hasta el registro final del proceso
en wineserver transcurrieron 0,07 s en la segunda traza. Ese intervalo
incluye la carga inicial del ejecutable, ntdll y ApiSet. La primera
conexión y asignación de datos compartidos de Notepad costaron 0,79 s.
Los procesos siguientes requirieron entre 0 y 0,03 s para conectar al
servidor ya activo, con resolución de 10 ms del invitado.

En la segunda traza, WineBoot completó a los 19,41 s del reloj del
invitado y RpcSs respondió a los 25,72 s. Ese tramo posterior incluye
la inicialización de notepad.exe y del escritorio de Wine con USER32.
La apertura mostró el marco a los 20,15 s desde el launcher. El trabajo
previo al marco se concentra en el arranque de servicios y en la
inicialización de la sesión y de la aplicación. Las comparaciones de
velocidad usan invitados separados sin trazas. Ver `classic-loader-trace-r1`
y `classic-loader-trace-r2`.

La compatibilidad anterior está en [la matriz](COMPATIBILITY.md). Incluye WordPad
con RTF, Notepad, una partida inicial de Half-Life 1.1.0.8 en un entorno anterior,
y pruebas sintéticas de DirectDraw, DirectInput, Win16, MSI y OLE. Word 97
tiene evidencia del asistente parcial, Photoshop 4 sigue pendiente, y FIFA 2000
tiene evidencia histórica de gráficos con una sesión completa por revalidar.

## Half-Life con el Classic PIC actual

Se probó la instalación local de Half-Life 1.1.0.8 con el paquete
Classic PIC, el kernel de la comparación y el mismo invitado TCG,
Pentium III, una vCPU, 192 MiB, IDE y VGA std. El script instalado
`INICIAR.BAT` inicia el juego en modo software y en ventana de 640 × 480.
Se usaron copias de la instalación y el staging verificó el hash de origen.

El marco de `hl.exe` apareció entre 29,05 y 32,51 s. La primera
captura del cliente mostró una pantalla negra. Otra corrida capturó
la introducción de Valve a los 48,90 s. Una tercera mostró el menú
principal a los 83,98 s desde la solicitud de arranque. La captura
programada pone un límite superior al tiempo de llegada al menú.
WineD3D registró un fallo al inicializar capacidades OpenGL en VGA std.
Las capturas y el serial están en `classic-halflife-menu-r{2,3,4}`.

Las dos corridas con entrada detectaron el menú cerca de los
58 s desde la solicitud. El clic sobre «Hazard Course» cerró el
menú en 2,90 y 3,28 s, incluida la observación QMP. Ambas corridas
llegaron a la pantalla de carga del nivel. En la más larga, la última
captura seguía en esa pantalla 75 s después de observar la respuesta
del menú. La partida en el nivel queda pendiente en este invitado.
Ver `classic-halflife-interactive-r{6,7}`.

## Entorno volátil y aperturas de KnownDLLs

Las marcas adicionales separaron la comprobación del prefijo
preinicializado, de 0,02 s en las dos trazas, de la construcción de
su entorno volátil, de 1,85–1,87 s. Esa etapa resuelve AppData,
el directorio del perfil y LocalAppData, además de publicar valores
de identidad en el registro. Empieza después del arranque del SCM
y antes de publicar KnownDLLs.

Se ensayó abrir los archivos KnownDLL relativos a un descriptor de
System32, con retorno a la ruta absoluta ante un fallo. Se superpuso
una sola variante de WineBoot. Services, kernel y prefijo fueron
idénticos. Las cuatro corridas pasaron escritura, portapapeles y
cierre normal.

| Orden | Apertura de KnownDLLs | Marco | Primer glifo observado | CPU de QEMU hasta el marco |
| ---: | --- | ---: | ---: | ---: |
| 1 | Control | 20,33 s | 21,67 s | 20,32 s |
| 2 | Relativa | 19,98 s | 21,18 s | 20,07 s |
| 3 | Relativa | 19,99 s | 21,09 s | 19,73 s |
| 4 | Control | 19,69 s | 20,75 s | 19,60 s |

El signo del resultado cambió al invertir el orden. En las trazas
separadas, la etapa KnownDLLs tomó 1,34 s en el control y 1,73 s en
la variante. Se retiró la apertura relativa. Las sondas de ambas
variantes abrieron y mapearon las mismas siete secciones, incluidas
USER32, GDI32, OLE32 y WS2_32. Ver
`classic-knowndll-{control,candidate}-r*`, `classic-knowndll-trace-*`
y `classic-knowndll-sections-*`.

### Compatibilidad de red en el control

Una sonda enlazada con `WSOCK32` inicializó Winsock 1.1 e intentó
abrir una conexión TCP local. El invitado Classic PIC y el Full PIC
de referencia devolvieron el mismo error `10047` al preparar el socket.
La capa Linux i386 del kernel congelado admite la familia `AF_UNIX`
para estos descriptores y devuelve `EAFNOSUPPORT` para `AF_INET`.
La limitación está presente en ambos controles con el mismo kernel.
El resultado delimita la compatibilidad de red y deja sin validar
el intercambio TCP de aplicaciones antiguas. Ver
`classic-winsock-stock` y `classic-winsock-full`.

## Tres escenarios de WineBoot

El arnés usa QEMU TCG con Pentium III, una vCPU, 192 MiB, IDE y VGA std.
El arranque en frío usa un invitado recién iniciado, un prefijo existente
y el launcher normal. La primera ejecución elimina el prefijo y su árbol
`C:` en una copia descartable. La reapertura conserva el wineserver de
la ejecución anterior y se registra aparte.

En `classic-wineboot-cold-detailed`, el cuerpo de WineBoot tomó
10,96 s y Notepad publicó su marco a los 21,05 s desde la solicitud
del launcher. Las marcas de diagnóstico delimitan estas etapas.

| Etapa | Tiempo |
| --- | ---: |
| Datos compartidos, registro de máquina, WinInit, renombres y claves previas a servicios | 0,16 s |
| Crear el proceso de Services y preparar su espera | 0,26 s |
| Espera del SCM | 6,86 s |
| Comprobar el estado del prefijo | 0,02 s |
| Preparar y publicar el entorno volátil | 1,95 s |
| Enumerar y crear KnownDLLs | 1,53 s |
| WinINet y RunOnce hasta señalar WineBoot listo | 0,18 s |

Dentro de la espera, el SCM seleccionó los servicios en 0,06 s después
de abrir RPC. MountMgr tomó 1,40 s, PlugPlay 1,59 s, EventLog 0,93 s,
nsiproxy 0,24 s, NDIS 0,37 s y WineBus 1,44 s. Las tres llamadas de
carpetas del entorno consumieron 1,69 s para AppData, 0,20 s para
el perfil y 0,01 s para LocalAppData. WineBoot importa Shell32 de
forma diferida y la consulta de AppData fue la primera de las tres.

En `classic-wineboot-fresh-detailed`, la instalación INF tomó
167,50 s. El launcher terminó de preparar el prefijo a los 179,83 s,
importó el tema en otros 5,27 s y obtuvo el primer marco de Notepad
a los 191,21 s. La traza mostró otra ejecución de WineBoot durante
la preparación del tema. El instalador devolvió 0 y el prefijo
quedó creado. La sonda en este escenario se limitó al marco.

Una segunda traza del prefijo vacío instrumentó SetupAPI y confirmó
que `PreInstall` y `DefaultInstall.NTx86` ejecutan la preparación
de archivos y registro una vez. WineBoot pasó 163,18 s en la
actualización del prefijo en esa corrida. En `BaseInstall`, los
archivos de representación de las DLL internas tomaron 100,41 s,
la cola de archivos 17,44 s, las actualizaciones de INI 0,33 s, el
registro COM y de DLL 19,78 s y las escrituras del registro 1,05 s.
Las secciones de servicios tomaron 1,79 s en `PreInstall` y 4,35 s
en `DefaultInstall.NTx86`. El instalador salió con 0 y Notepad mostró
su primer marco a los 187,61 s. Los intervalos localizan trabajo que
el instalador puede adelantar al preparar un prefijo de distribución.
Ver `classic-fresh-inf-trace` y `classic-fresh-inf-trace-build`.

La reapertura registrada en `classic-pic-reuse-verified` conservó
el PID de wineserver y verificó el glifo a los 6,84 s desde F7.
Estas tres mediciones corresponden a estados de arranque distintos.

### Preparación de carpetas y WinINet

La instalación puede resolver las carpetas de perfil y prepararlas
en disco. WineBoot sigue publicando el entorno volátil en cada sesión.
Los objetos de KnownDLLs y el estado del SCM pertenecen al wineserver
de la sesión. Los renombres pendientes y RunOnce deben ejecutarse
cuando los solicita un instalador. EventLog es un candidato separado
de arranque bajo demanda, con la prueba de servicio descrita arriba.

La primera variante ubicó su marca en `.update-timestamp`. El launcher
reescribe ese archivo y el experimento inicial siguió por la ruta
original. Con una marca independiente, la variante que sólo omitió
las consultas de carpetas llegó al depurador. WinINet importó Shell32
después de publicar KnownDLLs y los intentos de importar win32u
devolvieron `c0000005`. La superficie de conhost de esa corrida
queda excluida como medida de apertura de Notepad.

El candidato combinado verificó la configuración de carpetas del
perfil y WinINet antes de activar el atajo. Consultó las rutas
resueltas y sus directorios, comprobó `ProxyEnable` y difirió la
carga de WinINet hasta un cliente real. Ante una discrepancia, ambas
etapas siguieron el orden original. En la traza activa el cuerpo de
WineBoot pasó de 10,96 a 9,61 s. Las consultas y la publicación del
entorno bajaron de 1,95 a 0,11 s, y KnownDLLs subió de 1,53 a 2,05 s.

| Orden | Perfil preparado | Marco | Primer glifo observado | CPU de QEMU hasta el marco |
| ---: | --- | ---: | ---: | ---: |
| 1 | Control | 19,66 s | 20,93 s | 19,60 s |
| 2 | Carpetas preparadas y WinINet diferido | 20,24 s | 21,30 s | 19,95 s |
| 3 | Carpetas preparadas y WinINet diferido | 19,16 s | 20,13 s | 18,82 s |
| 4 | Control | 20,05 s | 21,38 s | 19,51 s |

Los cuatro arranques en frío verificaron escritura, portapapeles y
cierre. La reducción dentro de WineBoot quedó por debajo de la
variación entre pares en la primera interacción. El perfil estable
mantiene el arranque habitual. Los artefactos están en
`classic-prepared-fast-{control,candidate}-r*` y
`classic-prepared-{env-fixed,fast}-trace-candidate`.

La sonda de ambos perfiles leyó los mismos valores de `APPDATA`,
`LOCALAPPDATA`, `USERPROFILE`, `USERNAME`, `HOMEDRIVE` y `HOMEPATH`
desde un proceso Win32. Otra sonda comprobó `ProxyEnable=0` antes de
cargar WinINet en el candidato, abrió una sesión directa con
`InternetOpenW` y la cerró. Esta prueba cubre el primer cliente de
WinINet sin tráfico de red. WordPad abrió un RTF, editó su contenido,
guardó y reabrió el documento con el formato en negrita intacto.
Al redirigir la carpeta `Cache` en una copia del prefijo, la traza
registró el rechazo del atajo, ejecutó la etapa habitual de WinINet y
mostró la ventana de Notepad.

### Dependencias de la barrera de servicios

El SCM publica su RPC antes del arranque automático y señala
`SvcctrlStartedEvent` al terminar ese lote. Arrancar un servicio toma
el bloqueo de inicio del SCM. Consultar su estado puede devolver el
estado intermedio. Adelantar el evento permite que una aplicación
observe servicios pendientes y que solicite unidades o dispositivos
antes de completar su inicialización. Para diferir trabajo más allá
de esa barrera hace falta mantener la disponibilidad por recurso y
verificar los consumidores de cada servicio. MountMgr y PlugPlay
siguen en la ruta síncrona. WineBus también crea dispositivos de
teclado y ratón y participa en la enumeración de controladores de
juego, por lo que sus dependencias van más allá de la ventana inicial
de Notepad.

En la traza de frío, RpcSs arrancó a petición entre 25,53 y 26,63 s
del reloj de Wine. El primer marco de Notepad quedó registrado a los
21,05 s desde F7. RpcSs merece una prueba separada con un primer
cliente COM u OLE, porque su espera se situó fuera de la apertura de
Notepad en esta corrida.

### Proceso de controladores compartido

MountMgr, nsiproxy y NDIS usan un `winedevice.exe` con el grupo
`System Bus Extender`. WineBus abre otro para `WinePlugPlay`. En una
copia del prefijo se cambió únicamente el grupo del WineBus de serie
para probar la reutilización del primer proceso. Se mantuvieron el
binario, el modo de arranque y la espera de los controladores. La
traza registró que WineBus completó en 0,44 s frente a 1,44 s, y la
espera completa del SCM bajó de 6,86 a 5,85 s.

| Orden | Grupo de WineBus | Marco | Primer glifo observado | CPU de QEMU hasta el marco |
| ---: | --- | ---: | ---: | ---: |
| 1 | Original | 20,64 s | 22,27 s | 20,23 s |
| 2 | Compartido | 19,87 s | 21,03 s | 19,51 s |
| 3 | Compartido | 20,78 s | 22,27 s | 20,45 s |
| 4 | Original | 19,56 s | 20,64 s | 19,02 s |

Los cuatro ciclos pasaron escritura, portapapeles y cierre. Hubo
carga adicional del host durante la primera pareja, que se incluye
como observación. La segunda pareja favoreció al control. El cambio
de grupo queda en la imagen de ensayo. Ver
`classic-driverhost-{control,candidate}-r*` y `classic-driverhost-trace-candidate`.

Con el grupo compartido, DirectInput 5 adquirió teclado y ratón y
leyó su estado. WordPad abrió, editó, guardó y reabrió el RTF. La
sonda de ambos perfiles verificó que MountMgr, PlugPlay y WineBus
estaban en `SERVICE_RUNNING` y pudo acceder a la unidad `C:`. La
misma sonda salió con código 5 al intentar enumerar los procesos
con Toolhelp32 en ambos perfiles. El recuento por esa API quedó
sin verificar.

### Arranque preparado con servicios agrupados

La combinación prepara las carpetas del perfil, difiere WinINet,
usa EventLog bajo demanda y reutiliza el proceso de controladores
para WineBus. WineBoot mantiene las validaciones de carpetas y la
ruta habitual para prefijos que no cumplen las comprobaciones.

| Orden | Perfil | Marco | Primer glifo observado | CPU de QEMU hasta el marco |
| ---: | --- | ---: | ---: | ---: |
| 1 | Control | 20,17 s | 21,58 s | 19,67 s |
| 2 | Preparado | 17,55 s | 18,58 s | 17,08 s |
| 3 | Preparado | 18,01 s | 19,03 s | 17,52 s |
| 4 | Control | 20,00 s | 21,18 s | 19,44 s |

Los cuatro invitados fríos completaron escritura, portapapeles y
cierre. La primera interacción mejoró 3,00 y 2,14 s. En la traza de
diagnóstico, el cuerpo de WineBoot tomó 7,65 s frente a los 10,96 s
del control. El SCM inició cinco servicios y su espera tomó 5,10 s.
WineBus tomó 0,49 s, el entorno volátil 0,13 s, KnownDLLs 1,86 s y
RunOnce hasta la señal de listo 0,02 s. WineBoot registró la
inicialización diferida de WinINet. Los artefactos son
`classic-boot-combined-{control,candidate}-r*`
y `classic-boot-combined-trace-candidate`.
La copia de referencia `classic-boot-combined-image.img` tiene SHA-256
`f66ae601d83f6a5bf3273cf13e606594308efeaaa483234d6f6f6382ffab378e`.

En la imagen combinada pasaron la edición de RTF con WordPad, el
estado de teclado y ratón con DirectInput 5 y el registro, la consulta
y la revocación de un objeto COM vía RpcSs. EventLog empezó detenido,
aceptó las llamadas clásicas y completó la secuencia de inicio, paro y
reinicio por el SCM. Quedan por revalidar instalaciones y sesiones de
juego completas con esta imagen.

El candidato se puede reconstruir con las opciones `--profile classic`,
`--memory-pic`, `--sanitize-build-paths`, `--startup-modules-only` y
`--prepared-startup` de `ports/wine/scripts/build-wine.py`. Usar luego
`ports/wine/scripts/classic-stage-startup.py --prepared-startup` con el
build resultante y la imagen Classic PIC con prefijo configurado.
El staging aplica el marcador y los cambios de servicio a una copia,
y valida las dependencias de los módulos y la integridad BFS4. Full PIC
sigue disponible como referencia de recuperación.
La reconstrucción limpia reprodujo los dos módulos ELF, el registro de
máquina y usuario y ambos marcadores byte a byte. Los resultados de
compilación y staging están en `classic-boot-prepared-replay-{build,image}`.
La traza de `ntoskrnl` abrió dos grupos de controladores en el control
y uno en el candidato reconstruido, con Notepad visible en ambas
corridas. Ver `classic-winedevice-trace-{control,candidate}`.
