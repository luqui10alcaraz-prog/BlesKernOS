# Fase 5: integración de recursos remotos en VFS

Estado: implementación parcial de unidades BKFS de solo lectura. Las fases 5 y
6 no están terminadas y todavía no existe una interfaz gráfica para montarlas.

## Restricciones verificadas en el código

- El VFS distingue descriptores FAT/BFS4 e ISO9660, y las operaciones de
  archivos públicas usan el dominio global `KDOMAIN_VFS`. Una espera de red
  bajo ese dominio bloquearía operaciones locales y podría impedir que un
  servicio de usuario atienda solicitudes que necesiten el propio VFS.
- Vision ya dispone de un patrón de IPC que libera los dominios antes de
  esperar y los restaura después. Sirve como referencia, pero su protocolo y
  ciclo de vida son específicos de Vision; no es un proveedor de archivos.
- BKFS 1.0 recibe lecturas por desplazamiento y subidas secuenciales con hash
  y publicación sin sustitución. No ofrece escritura aleatoria, truncado ni
  reemplazo seguro. Un montaje que acepte estas operaciones debe proporcionar
  garantías adicionales reales; no basta con traducirlas a WRITE y COMMIT.
- La API de archivos existente devuelve principalmente booleanos o `-1` y no
  expresa todos los estados remotos. Hay que mantener compatibilidad y definir
  cómo exponer errores más detallados sin confundir desconexión, denegación y
  destino existente.
- Una entrada de montaje no debe considerarse autenticada por haber aparecido
  en LAND. El servicio nativo actual solo admite invitados y no cifra tráfico.

## Requisitos de diseño pendientes

El despacho de operaciones remotas debe integrarse en las rutas y descriptores
del VFS utilizados por aplicaciones y diálogos. El proveedor no debe esperar
con el dominio global retenido. Las referencias al montaje, descriptor y
solicitud necesitan protección frente a desmontaje, cierre concurrente,
salida del proceso, caída del proveedor y respuesta tardía. Deben establecerse
límites de solicitudes y memoria, tiempos de espera y comportamiento explícito
de reconexión. No se debe repetir una operación mutante automáticamente si no
se sabe si el servidor la llegó a confirmar.

La edición de archivos existentes requiere definir y probar publicación
transaccional de extremo a extremo. Hasta entonces deben rechazarse los casos
que pudieran destruir el contenido anterior. Las pruebas deben incluir cierre
fallido, disco lleno, desconexión, competidores y reinicios, además de la
validación de BFS4 y FAT; una compilación no demuestra estas garantías.

## Transporte interno para un proveedor VFS

`kernel/api/vfs_remote.c` incorpora una cola interna limitada a ocho
solicitudes, con hasta 4096 bytes por mensaje, rutas acotadas e identificador
de 64 bits. La espera libera los dominios del llamador y se recuperan después;
el cierre del proveedor o del proceso solicitante cancela las solicitudes
pendientes. Una respuesta tardía o de otro proceso no se acepta. Los campos
no utilizados se limpian antes de entregar un mensaje. La limpieza se conecta
al ciclo de vida de procesos existente.

El VFS dispone de montajes temporales `/NET0` a `/NET7` mediante
`bk_network_mount(slot, ip, recurso)` y `bk_network_unmount(slot)`. La unidad
consulta el servidor antes de montarse, rechaza un nombre local existente y no
permite desmontarse mientras conserva descriptores abiertos. El proveedor BKFS
está en `system/services/lanmount.c` y permanece desactivado por
defecto; su backend consulta recursos y permisos, enumera, consulta propiedades,
lee por bloques y crea, renombra o elimina entradas según el permiso del
servidor. Abre una conexión por solicitud y no implementa escritura de archivos
ni sustitución. La consulta de propiedades de un archivo recorre el directorio
remoto y tiene un límite de 8192 entradas y aproximadamente 10 segundos; puede
fallar en carpetas grandes o servidores lentos. La interfaz del proveedor comprueba el
PID del servicio adoptado para `/SYSTEM/SERVICES/LANMOUNT.BEX` en cada llamada
y copia mensajes mediante las funciones de memoria de usuario. Un error al
copiar una solicitud vuelve a ponerla en cola. Deben completarse las operaciones
y proteger las referencias y generaciones de montajes y descriptores mientras
el dominio VFS está liberado. No se debe repetir automáticamente una mutación
cuyo resultado sea incierto. La identidad del gestor de servicios no sustituye
un sistema de usuarios ni autentica al servidor de red.

La prueba `tests/lan/test_vfs_remote.c` ejercita el código de la cola en host
con hilos y sustitutos de los eventos del planificador: respuesta, tiempo de
espera, respuesta tardía, proceso equivocado, salida del cliente o proveedor,
cola llena, datos excesivos, errores de copia y limpieza de memoria. La prueba
de host no equivale a un intercambio de archivos entre procesos en el sistema
operativo. La regresión LAN de dos VM solo comprueba que el cambio de ciclo de
vida no rompe ese escenario existente.

`tests/lan/run_vfs_provider_gate.py` arrancó una imagen temporal en QEMU con
un servicio de prueba en la ruta autorizada y una aplicación ordinaria: el
primero se registró, rechazó una respuesta con puntero inválido y la segunda
fue rechazada también después de que el servicio estuviera listo. La evidencia
está en `build/lan-phase5-vfs-provider-gate-badptr/`. Esta prueba comprueba la
autorización y copia de entrada, no el transporte completo de una solicitud ni
el acceso a archivos remotos. El servicio de prueba solo existe en la imagen
temporal; no habilita un servicio ni una unidad en las imágenes originales.
La regresión de archivos con dos VM E1000 y hub/NAT pasó con el núcleo de la
interfaz en `build/lan-phase5-provider-api-lan-regression/`.

El código real del backend se ejecutó desde una aplicación de prueba en dos VM
con un servidor BKFS real y E1000/hub/NAT: recurso público y protegido, lectura,
enumeración, denegación en un recurso de solo lectura y operaciones de
carpetas pasaron antes y después de reiniciar. El servicio real también se
registró y declaró listo en una VM independiente.
Evidencias: `build/lan-phase5-backend-real-e1000/` y
`build/lan-phase5-real-provider-start/`.
La repetición `build/lan-phase5-backend-stat-eof/` añadió propiedades y lectura
después del fin de archivo; el servicio final volvió a iniciarse en
`build/lan-phase5-provider-final-start/`. El servidor BKFS actualizado devuelve
cero bytes en esa lectura; los servidores anteriores pueden devolver error.

La consulta SDK `bk_network_share_probe` permite consultar un recurso y sus
flags mediante el servicio opcional. La prueba de dos VM E1000/hub/NAT en
`build/lan-phase5-provider-ipc-e1000/` pasó antes y después de reiniciar: una
aplicación llamó al kernel, el broker entregó la solicitud a LANMOUNT y el
proveedor consultó el servidor BKFS real; se comprobó tanto un recurso público
con escritura como uno protegido que el servidor no enumera. Esto verifica el
IPC de consulta; esa prueba no incluía todavía la apertura de archivos.
Se repitió con RTL8139 en `build/lan-phase5-provider-ipc-final-rtl/`. La prueba
`build/lan-phase5-provider-default-off/` arrancó una imagen temporal con el
proveedor instalado y comprobó que el gestor lo registra desactivado, sin PID.
La repetición `build/lan-phase5-provider-ipc-userptr/` comprobó además que la
consulta SDK rechaza una dirección de memoria inválida sin detener el sistema.

`build/lan-phase5-vfs-mount-read/` cubrió montaje, conflictos de nombre,
propiedades, listado, cambio de directorio, lectura por descriptor y lectura
completa, EOF y rechazo de desmontaje con archivo abierto mediante dos VM E1000
con hub/NAT y reinicio. La tabla de montajes solo vive en memoria; no aparecen
todavía en el escritorio o el explorador, no hay opciones gráficas ni escritura,
identidad de archivo remota ni paginación de memoria. La lectura abre una
conexión por solicitud y puede ser lenta. Los descriptores nativos existentes
no tienen aún limpieza específica al terminar inesperadamente su proceso, por
lo que un descriptor abandonado puede impedir el desmontaje. Las rutas locales
con nombres de montaje se rechazan mientras el montaje está activo.
El tamaño se captura al abrir y BKFS no ofrece una instantánea de lectura: si
otro equipo modifica el archivo durante la lectura, esta puede combinar datos
de distintas versiones. La lectura montada aún no verifica SHA-256.
El mismo escenario pasó con RTL8139 y dos CPU virtuales por máquina en
`build/lan-phase5-vfs-mount-read-rtl-smp/`. La prueba de host
`tests/lan/test_vfs_network.c` cubre conflicto de nombres, rechazo de respuestas
malformadas, desmontaje con referencias y una respuesta que llega después de
desmontar y volver a montar la misma unidad.

## Investigación del reemplazo BFS4 (2026-11-28)

La inyección de un fallo en la primera escritura del diario reveló que el
reemplazo devolvía error pero dejaba alterado el índice de directorios en RAM.
La recuperación recarga ahora la imagen persistida y el diario también cuando
el fallo ocurre antes de que `journal_active` se marque, o al confirmar el
checkpoint. Si un dispositivo informa error después de escribir, la operación
puede haber quedado confirmada: el error no permite deducir que el destino
conserve el contenido anterior. Si la recuperación falla, se mantiene la
cuarentena de escrituras del volumen.

En el host, `tests/storage/test_journal.py` verificó el reemplazo frente a 91
cortes por sector y 90 errores inyectados antes y después de persistir el
sector, comprobando los bytes en memoria y tras remontar. También pasaron los
cortes de las demás operaciones y la regresión del desfragmentador. En dos VM
E1000 se repitió la prueba LAN con hub y NAT y el kernel modificado. Una
segunda prueba con dos VM RTL8139 y 16 bloques BFS4 libres pasó antes y
después de reiniciar: rechazó la subida y preservó el destino previo. Estos
resultados no demuestran garantías frente a todos los dispositivos, cachés de
escritura ni cortes físicos. FAT y la confirmación de extremo a extremo siguen
pendientes; BKFS mantiene deshabilitada la sobrescritura.

## Agrupación de tramas BKFS (2026-11-28)

El cliente y el servidor agrupan cabecera y cuerpo contiguos antes de llamar
al envío TCP. El protocolo en la red no cambia y el receptor sigue aceptando
fragmentos arbitrarios. El cliente aumenta su buffer en 16 bytes; cada sesión
del servidor incorpora también 16 bytes. No se guarda el archivo completo.
La pila TCP sigue esperando un ACK por segmento, por lo que esta mejora no
elimina la limitación de ventana ni demuestra un rendimiento de hardware real.

En dos VM RTL8139, QEMU TCG, 128 MiB y un CPU por VM, se transfirió 1 MiB
con verificación de contenido antes y después de reiniciar. Antes: subida
26,36/27,33 s y descarga 25,75/26,87 s. Después: subida 21,07/22,87 s y
descarga 20,64/22,70 s. Esto equivale aproximadamente a 37,5–39,8 KiB/s antes
y 44,8–49,6 KiB/s después. Son dos mediciones por versión, no una garantía
de rendimiento. Los logs están en `build/lan-phase5-bench-frame-before/` y
`build/lan-phase5-bench-frame-after/`.

El contador del servicio informó 131072 bytes en reposo y 262144 durante
la sesión, con la misma resolución de asignación antes y después. Los ticks
de CPU variaron entre ejecuciones y el contador puede omitir hilos ya
terminados; no permiten una comparación fiable de consumo de CPU. Una prueba
de host adicional comprueba una trama máxima y respuestas fragmentadas, una
petición vacía y el rechazo de un identificador de respuesta incorrecto.
La regresión E1000 con hub/NAT y dos subidas concurrentes con RTL8139 también
pasaron antes y después de reiniciar, en carpetas de evidencia independientes
`build/lan-phase5-coalesced-e1000/` y `build/lan-phase5-coalesced-parallel/`.
