# Informe de la etapa experimental Wine Classic

La reanudación del 29 de noviembre validó Core PIC a 129, 160 y
192 MiB en TCG Pentium III con prefijo existente y dos ciclos de
Notepad, teclado, portapapeles y salida normal. A 128 MiB, esos
ciclos pasaron en un kernel de diagnóstico con política de arranque,
reparto del pool y tope de tareas ajustados. Los medios de prueba
conservan la política de arranque distribuida. Classic PIC pasó
dos ciclos a 256 MiB. Se verificaron WineMine y pausa/reanudación de
WinMM en ambos perfiles, junto con el ciclo del SCM de EventLog en
Core. Los detalles y límites se mantienen en [PROGRESS.md](PROGRESS.md).

En la captura estable con Core PIC a 192 MiB se midieron 85,302 MiB de
RAM global administrada tras compactar el estado de señales. A 128 MiB
el kernel de diagnóstico midió 79,191 MiB y regresó a 19,169 MiB
después del cierre, frente a 19,001 MiB al comenzar. Las capturas
conciliaron el pool, y los cierres verificados dejaron cero zombis.
[Auditoría](MEMORY_AUDIT.md).

Los medios r2 ATA y USB de Core y Classic pasaron BFS4, arranque TCG
y reconstrucción por SHA-256. El instalador BKL3 ahora conserva los
modos de los archivos que empaqueta. Ambos CD nuevos completaron la
instalación en ATA vacío y conservaron hashes y modos de 2.954
archivos Wine en Core y 2.994 en Classic. La referencia Full sigue
disponible con el mismo SHA-256.
[Medios](HARDWARE_TESTS.md).

Classic r2 verificó DirectDraw 2D en ventana y pantalla completa
y una escena OpenGL 1.2. WordPad en Classic editó, guardó y reabrió un
RTF con negrita. En Core PIC, el ensayo D3D9 no encontró un
adaptador con soporte. La validación sigue abierta por el arranque
intermitente de ventanas, Direct3D, la persistencia de EventLog y
la continuidad de audio. Word 97 y juegos comerciales
requieren medios autorizados. Dell Latitude C600 y Acer TravelMate 250
requieren pruebas físicas. [Límites](KNOWN_ISSUES.md).

Core se compiló como perfil independiente, excluyendo 36 módulos. El
medio resultante pasó Notepad con prefijo existente a 256 MiB y con una
unidad C: vacía a 512 MiB. Full y Core también pasaron el guardado y la
recarga de un enlace por OLE/COM y un envío PCM mediante WinMM a AC97
emulado. Se verificó BFS4 y el arranque nativo de las imágenes ATA y USB
con el kernel de las pruebas. En USB, Notepad salió antes de mostrar una
ventana. Classic excluye 16 módulos, conserva las DLL versionadas de
D3DX9 y pasó Notepad con prefijo existente y recién creado. También pasó
WinMM y llegó al reposo nativo por USB UHCI.
[Resultados de los perfiles compilados](INTERNAL_RUNTIME.md)
[Medios](HARDWARE_TESTS.md#candidato-core-compilado).

El CD de Classic arrancó en QEMU sin disco duro. Los cuatro paquetes
BKL3 suman 3.813 archivos con CRC verificado, y 1.816 hashes coinciden con
el staging de Wine Classic. El instalador agrupa el runtime de Wine en
el paquete opcional. El bootstrap se instaló en un ATA vacío y abrió
el asistente gráfico sin CD. El primer ensayo agotó su plazo con la
extracción al 99 %. El reintento en el mismo disco completó la instalación,
activó el arranque normal y conservó los hashes de los 1.816 archivos de
Classic del manifiesto. Notepad pasó el ciclo completo desde una copia
de ese disco instalado a 512 MiB en QEMU.
[CD de prueba](HARDWARE_TESTS.md#candidato-classic-compilado).

En una pareja de pruebas del arranque de Wine, los recortes de Bluetooth
y refresco XDG coincidieron con una caída de 41,410 a 26,400 s hasta la
primera superficie, de 40,54 a 25,39 s de CPU de QEMU y de 68,826 a
60,377 MiB de lecturas IDE virtuales. En orden inverso se midieron
40,220 frente a 32,440 s, 37,66 frente a 30,44 s de CPU de QEMU y 69,711
frente a 57,488 MiB de lecturas. La diferencia de RAM activa fue −4.680 y
+11.476 bytes en cada pareja. La segunda coincidió con actividad de otra
VM. [A/B de los recortes internos](INTERNAL_RUNTIME.md#comparación-funcional-de-ambos-recortes).

Cambiar EventLog de automático a bajo demanda en una copia de Core
redujo la RAM activa muestreada en 5,86 MiB, con un proceso y cuatro
hilos menos. Notepad pasó en ambas variantes. El probe llamó a las API
clásicas de eventos con el servicio detenido y lo arrancó explícitamente.
El selector optativo de build para prefijos nuevos de Core y Classic
está en diagnóstico porque `StartServiceA` falló al probar un prefijo
recién creado. [A/B y alcance](INTERNAL_RUNTIME.md#eventlog-bajo-demanda).

En un A/B de Full con Notepad, la limpieza periódica del kernel redujo
la RAM física global después del cierre de 75,03 a 27,04 MiB. El recuento
de tareas zombis sin liberar bajó de 15 a cero. Ambos cierres pasaron.
La RAM con Notepad abierto siguió en torno a 133,5 MiB y la primera
superficie tardó 30,480 s en control y 35,150 s con el cambio. Se necesita
repetición para evaluar el impacto sobre el arranque.

Agrupar los descriptores pequeños de archivo redujo la RAM activa muestreada
de 133,47 a 132,39 MiB en otro A/B de Full. Los dos casos quedaron en
27,04 MiB al cerrar. Classic también completó dos aperturas y cierres con
la recolección periódica, con salida 0 en ambos ciclos.

En Core con 192 MiB, el kernel v2 agotó marcos durante `fork` tanto sin
swap como con swap ATA habilitado. Una variante que usa RAM a ambos lados
de la ventana ELF llegó a mostrar Notepad. Con 48 MiB de heap, el fixture
registró fallos de asignación de VFS antes de completar la prueba de entrada.
Al aumentar el heap a 56 MiB se volvió a observar falta de marcos durante
`fork`. A 248 MiB, Core v2 completó un ciclo de teclado, portapapeles y
cierre, con 0,18 MiB de RAM global adicional al terminar.
La repetición a 192 MiB con 48 MiB de heap completó un ciclo con teclado,
portapapeles y cierre. Hubo dos fallos de asignación en el staging de
pintura, y la RAM muestreada volvió de 122,72 MiB a 26,86 MiB tras cerrar.
Con el candidato que ajusta el acceso a BFS4 tras fallar la caché, dos
ciclos a 200 MiB pasaron sin swap ni fallos de asignación registrados.
La primera superficie tardó 40,840 y 41,480 s. Después de cerrar quedó
aproximadamente 0,19 MiB de RAM global sobre la muestra inicial.
[Resultados de memoria](BASELINE.md#distribución-de-memoria-en-core-con-192-mib).

La segunda ronda produjo tres paquetes de runtime distintos. Full ocupa
439.687.586 bytes lógicos, Classic ocupa 350.419.790 bytes (20,30 % menos)
y Core ocupa 331.707.514 bytes (24,56 % menos). Los candidatos anteriores
de 352.665.709 bytes corresponden al ensayo que solo separaba SDK y
manuales. La baja de tamaño incluye ambas rondas y no mide el ahorro de RAM.
Los dos candidatos v1 aprobaron Notepad en TCG y las cinco pruebas de
herramientas pasaron. El probe DirectDraw falló antes del readback en los
tres perfiles con VGA std. Dos ciclos de Full en el mismo invitado dieron
30,710 y 36,190 s hasta primera superficie y volvieron a 8 procesos/10
hilos tras cerrar. Las muestras tardías siguieron en 74,89 y 75,33 MiB
frente a 26,83 MiB antes de la primera apertura.

Proyecto en curso. Aún no hay evidencia suficiente para recomendar Wine
Classic para BlesKernOS 1.0, cambiar el perfil predeterminado ni certificar
Word 97 con 32 MiB o Wine Classic con 64 MiB.

Se implementaron medición y empaquetado conservador. El tamaño lógico del
rootfs original es 439687586 bytes y el candidato sin SDK/manuales es
352665709 bytes: diferencia 87021877 bytes (19,7918 %). Esto describe archivos,
no consumo físico de RAM ni rendimiento. Full conserva sus archivos originales.
En esa primera ronda Core y Classic compartían los módulos de runtime.

La copia instalada BFS4 también se redujo: 440140045 → 353118168 bytes
lógicos; extents de datos 451121152 → 360448000 bytes. Capacidad raw fija.
El inventario verifica identidad por hash del runtime retenido y BFS4 limpio.
Se preparó `build/wine-classic/image-classic/test.img` como candidato; todavía
no es una certificación de medio físico Dell C600 o TravelMate.

Notepad del runtime original pasó teclado y portapapeles antes/después de
reiniciar Vision en TCG 256 MiB. La primera superficie medida aparte fue
31,790 s; no se ha demostrado una mejora de tiempo por retirar SDK/manuales.

El candidato también pasó esa batería Notepad. El escritorio nativo original
alcanzó reposo en 16/24/32/48/64/128/256 MiB bajo TCG Pentium III; esto no
levanta el bloqueo Wine <=128 MiB. Se generó medio USB con archivos idénticos
al ATA candidato y BFS4 limpio. Un arranque UHCI agotó 90 s y la repetición
alcanzó reposo en 39,047 s: hay evidencia de arranque virtual, no de tiempo
estable ni funcionamiento físico.

RAM con aplicaciones, pico absoluto, inicio frío/caliente, CPU, DLL activas,
compatibilidad, estabilidad y mínimos comprobados de los perfiles optimizados:
pendientes de comparación. Ver BASELINE.md para las muestras originales.
No calcular mejoras porcentuales para campos aún sin medir.

No se han descartado optimizaciones de runtime por benchmarks; todavía no
se han ensayado. La siguiente decisión depende de cerrar la línea base y
validar dependencias dinámicas. Deducción de archivos duplicados, lazy loading,
heaps/pilas y rutas gráficas requieren pruebas específicas antes de activarse.
