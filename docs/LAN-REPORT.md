# Servicios LAN: informe de implementación y validación

## Fases 3 y 4: implementación y límites

`NETWORK_NEIGHBORHOOD.BEX` es una ventana que lee la
instantánea del servicio LAND, ordena los vecinos por grupo y nombre, conserva
la selección por MAC y permite solicitar actualizaciones y búsquedas por IPv4
en un hilo de trabajo. Incluye un menú contextual de propiedades, probado
con un vecino en QEMU. Permite explorar recursos y directorios, transferir
archivos y crear accesos directos de red en el escritorio. Usa iconos KDE1 y
mantiene las operaciones de red fuera del hilo gráfico.

La compartición está desactivada por defecto. Hay un servidor
para recursos con acceso de invitados expresamente habilitado; se probaron en
dos VM la lectura, las operaciones básicas de carpetas, la subida por bloques,
la cancelación y la comprobación SHA-256. La pestaña Compartir permite editar
recursos persistentes y controlar el servicio. Los recursos sin invitados
permanecen inaccesibles: la autenticación protegida no está implementada.
La API TLS existente
es de cliente HTTPS; CRYPTO.LBS ofrece SHA-256,
HMAC y entropía por hardware cuando está disponible, pero no representa un
canal de servidor autenticado. El servidor autoriza cada solicitud y utiliza
directorios anclados y operaciones VFS confinadas; rechaza enlaces simbólicos
y publicar una unidad completa. Los accesos de invitados no están cifrados y
deben usarse solo en una red local de confianza.
La fuente segura de CRYPTO.LBS requiere RDRAND y devuelve no disponible en
procesadores sin esa instrucción; no debe reemplazarse con relojes o PID.

La prueba `tests/lan/run_neighborhood_vm.py` comprueba el arranque de la
ventana en una VM aislada. También se capturó la ventana mostrando un vecino
en dos VM y sus propiedades, con iconos KDE1. La prueba de apertura confinada
en QEMU comprobó enlaces internos y externos, recorridos inválidos y 80
intercambios concurrentes de enlaces frente a 160 aperturas. No constituye
una auditoría completa ni valida transferencia o acceso remoto. La
validación física y la identificación de la causa en la TravelMate continúan
pendientes; el diagnóstico Ethernet se describe en `platform/ethernet-diagnostic.md`.

Para probar el avance, crear **dos copias independientes** de
`build/lan-phase34-validation-kde1-v3.img` y conectarlas a la misma Ethernet virtual
aislada, con MAC distintas. Configurar IPv4 de la misma subred y nombres
distintos mediante el panel, arrancar LAND y abrir «Entorno de red» en ambas.
«Actualizar» solicita un anuncio y «Buscar IP» solicita descubrimiento de una
dirección local. Si el servicio o el enlace está detenido, la ventana lo
indicará; la lista puede tardar hasta el intervalo de expiración en retirar un
equipo. Las imágenes derivadas de una instalación existente pueden contener
configuración y archivos de esa instalación. Para publicar una carpeta, use
«Compartir...» en el explorador o la pestaña Compartir del panel, habilite
invitados explícitamente y arranque el servicio de archivos. No publique datos
privados en una red donde no confíe en todos los participantes.

La imagen de validación tiene SHA-256
`ccd3641122f9a01d9a85d0e10f5b81acb145818901d55f1c7dd49493ad701ca1`.
El creador comprobó BFS4 antes y después de copiarla; también se arrancó hasta
el escritorio de Vision en QEMU con `-snapshot`. No se sustituyó la imagen de
origen. La imagen deriva de una instalación existente: puede incluir sus datos
y configuración, por lo que debe revisarse antes de compartirla.

Un ejemplo con dos copias `nodo0.img` y `nodo1.img`, QEMU instalado y la primera
VM ya arrancada antes de iniciar la segunda:

```text
qemu-system-i386 -m 128 -drive file=nodo0.img,format=raw,if=ide -netdev socket,id=lan,listen=127.0.0.1:45212 -device rtl8139,netdev=lan,mac=52:54:00:90:10:01
qemu-system-i386 -m 128 -drive file=nodo1.img,format=raw,if=ide -netdev socket,id=lan,connect=127.0.0.1:45212 -device rtl8139,netdev=lan,mac=52:54:00:90:10:02
```

En cada copia configure, por ejemplo, `10.9.0.10` y `10.9.0.11` con máscara
`255.255.255.0`, nombres distintos y el mismo grupo. Active LAND en ambas. En
una, cree una carpeta de prueba, publíquela con invitados habilitados y active
el servicio de archivos; desde la otra, abra Entorno de red y navegue al recurso.
Este enlace virtual aislado no proporciona por sí mismo DHCP ni salida a Internet.

Para descargar varios archivos de una página, marque sus casillas, abra el
menú contextual y elija «Descargar marcados». Indique la carpeta de destino
existente. La ventana transfiere los archivos consecutivamente y se detiene
ante el primer error; los ya terminados se conservan. Las casillas se limpian
al actualizar o cambiar de página. La subida usa el botón «Subir archivo...».

## Estado

Se reutilizan la pila Ethernet/IPv4 y sus controladores, el archivo de perfiles
de red y el administrador de servicios existentes. Se añadieron el panel de
red, identidad persistente, el proceso `LAND.BEX`, un protocolo UDP versionado,
una instantánea de vecinos para aplicaciones y controles para visibilidad,
arranque y detención. `LANFILES.BEX` proporciona archivos compartidos; las
impresoras siguen deshabilitadas.

La pila amplía la cola UDP a cuatro datagramas por socket y contabiliza bytes
de trama, errores de envío y descartes en la frontera común. Se corrigió la
inicialización de conexiones TCP entrantes y la validación de los campos de IP
manual cuando se selecciona DHCP. La pila admite DNS primario y alternativo,
configurados manualmente o recibidos por DHCP. DHCP, DNS y ping se ejecutan
fuera del hilo de la ventana. El protocolo, el formato de configuración y los límites están
documentados en [LAN.md](LAN.md).

## Verificación realizada

- Dos VM independientes con RTL8139: descubrimiento y anuncio del servicio de
  archivos, lectura de invitados, denegación de un recurso protegido y escritura
  según permisos. La prueba gráfica cubrió navegación, subida, descarga, creación,
  cambio de nombre y eliminación de carpetas, descarga de dos archivos marcados y
  creación y apertura de un acceso directo. Se compararon archivos persistidos.
- Dos subidas simultáneas de 64 KiB y verificación de integridad, repetidas tras
  reiniciar. Las pruebas de confinamiento incluyen sustitución concurrente de la
  carpeta publicada y enlaces simbólicos. El servicio también se probó en SMP.
- Un directorio BFS4 de 270 archivos se enumeró en 18 páginas en dos arranques.
  El servidor rechazó operaciones desconocidas y bloques de subida fuera de
  orden y siguió respondiendo a HELLO.
- Con 16 bloques BFS4 libres, una subida de 1 MiB recibió error al confirmar:
  el servidor retiró el temporal y conservó un archivo previo. Se repitió tras
  reiniciar. En esta prueba el VFS aceptó los bloques en caché y comunicó la
  falta de espacio al cerrar, no durante la recepción.
- Pruebas host de encuadre, rutas, registro de recursos, acceso directo, ARP,
  paginación FAT y confinamiento VFS; compilación de las cabeceras SDK en ambos
  órdenes de inclusión. Las pruebas host no sustituyen las de VM o hardware.
- El navegador incluido en la imagen cargó una página HTTP de un servidor de
  prueba local y desplazó su contenido en QEMU TCG. La evidencia está en
  `build/lan-browser-regression/`.
- Dos VM independientes con RTL8139 y una Ethernet virtual aislada: IP fija,
  ICMP en ambas direcciones, UDP, TCP, nombres, grupos y descubrimiento. Se
  repitió tras reiniciar ambas VM. Se comprobó además parar y arrancar el
  servicio en una VM y volver a descubrir al otro equipo.
- El mismo escenario con DHCP proporcionado por un servidor de prueba en la
  Ethernet virtual, antes y después de reiniciar. Se comprobó la resolución
  mediante el DNS alternativo cuando el primario no responde.
- Desconexión de una NIC virtual: expiración real del vecino y recuperación
  tras volver a habilitar el enlace.
- Equipo oculto frente a otro visible, también después de reiniciar: el
  primero descubre al segundo y no es descubierto por él.
- Inyección de datagramas de descubrimiento malformados en las dos VM: los
  servicios permanecieron activos y no añadieron vecinos falsos.
- Panel en Vision: capturas de cinco pestañas, aplicación de IP fija y DNS,
  renovación DHCP, controles del servicio, guardado de identidad y visibilidad,
  cancelación y persistencia tras reiniciar. Se comprobó que el cambio de
  pestaña funciona durante una espera de DNS.
- Pruebas host de protocolo, UDP, contadores Ethernet, DHCP/RTL8139 y ventana
  TCP; pruebas host del API HTTP del navegador y los comandos de red.

Las ejecuciones y su alcance exacto están en `tests/lan/evidence/`; los
resultados de host y compilación deben volver a ejecutarse al cambiar código.
Las pruebas VM usan imágenes desechables y no modifican la imagen de usuario.

## Recursos medidos

En QEMU TCG con dos VM y RTL8139, una subida y una descarga verificadas de
1 MiB tardaron respectivamente 26,44 y 25,91 segundos en una ejecución y
26,09 y 25,68 segundos tras reiniciar: aproximadamente 39–40 KiB/s. El contador
de `LANFILES` informó 131072 bytes en reposo y 13–18 ticks durante intervalos
de unos cinco segundos; durante una sesión de 262144 bytes se observaron
296–298 ticks en aproximadamente 52 segundos. Son mediciones de ese entorno,
no resultados de una máquina física. El contador de proceso suma hilos vivos
y puede omitir trabajo de hilos ya terminados.

En las VM de 128 MiB, el contador de memoria por proceso informó 131072 bytes
para el servicio. Durante intervalos de aproximadamente cinco segundos con
el servicio activo, el contador de CPU no avanzó a su resolución de 100 Hz;
esto no mide con precisión trabajos más cortos que un tick ni el costo del
controlador dentro del kernel. La cola UDP añade hasta tres buffers de 1472
bytes por cada uno de los ocho sockets UDP frente al diseño anterior. Los
contadores de red son de 32 bits y pueden desbordarse en ejecuciones largas.

## Límites y trabajo pendiente

- La arquitectura de NIC y varios controladores mantienen estado global por
  familia y registran un solo adaptador activo. El panel enumera dispositivos
  PCI de red, pero no permite seleccionar o apagar individualmente placas.
- La pila admite DNS primario y alternativo configurables; los servidores de
  reserva adicionales existentes no son configurables desde este panel. La
  velocidad de enlace y los errores físicos no están disponibles de forma común.
- La interfaz de vecinos es una instantánea local y un buzón de solicitudes.
  Los anuncios no están autenticados y pueden suplantarse en la misma red.
- La autenticación protegida, el cifrado y la sobrescritura confirmada no están
  disponibles. Las transferencias rechazan destinos existentes y no dañan el
  archivo anterior. En FAT, la sustitución existente publica el nuevo contenido
  antes de completar la limpieza y puede devolver error después de cambiar el
  destino; en BFS4 el renombrado actual elimina primero el destino existente.
  BFS4 dispone de un diario de deshacer, pero no se ha validado una sustitución
  con la garantía requerida ante todos los errores y cortes. El servicio no
  ofrece acceso a recursos sin invitados.
- El protocolo expone tamaño y atributos disponibles, pero no fechas: la API
  actual de enumeración no las entrega. La interfaz permite marcar archivos
  de la página actual y descargarlos en secuencia; la subida se realiza de a
  un archivo. El servidor admite hasta tres conexiones concurrentes.
- El protocolo usa bloques, pero el VFS puede almacenar el archivo temporal en
  caché: BFS4 cambia a escritura por bloques al superar 1 u 8 MiB, según la RAM;
  FAT puede exigir hasta 64 MiB de caché y rechaza escrituras mayores. En equipos
  con poca RAM el límite práctico puede ser menor.
- No se han realizado pruebas en hardware físico. Las pruebas de host no
  sustituyen pruebas en las diferentes tarjetas y revisiones reales.
- Quedan pendientes las pruebas de disco lleno con otros sistemas de archivos y
  de cortes de energía en hardware; la prueba de espacio realizada usa BFS4.

La fase 3 consume `bleskernos_lan_client.h` y sus estructuras
versionadas. Antes de usar nombres o recursos remotos como autoridad de
seguridad habrá que agregar autenticación: los anuncios LAN actuales se
pueden suplantar desde la misma red.

## Archivos principales

- Servicio e interfaces: `system/services/land.c`, `sdk/include/bleskernos_lan.h`,
  `bleskernos_lan_protocol.h` y `bleskernos_lan_client.h`.
- Archivos compartidos y escritorio: `system/services/lanfiles.c`,
  `programs/network_neighborhood.c`, `programs/filebrowser.c`,
  `system/desktop/deskmanager.c` y las cabeceras públicas `bleskernos_lan_files*`,
  `bleskernos_lan_shares*` y `bleskernos_lan_shortcut.h`.
- Confinamiento y paginación: `kernel/drivers/core/vfs.c`,
  `kernel/drivers/storage/fat.c` y `kernel/drivers/storage/bfs4.c`.
- Panel y empaquetado: `system/control/network.c`,
  `system/control/control_panel.c`, `Makefile`, `tools/build_fat32_ata.py`,
  `tools/build_admin_image.py` y `tools/update_user_image.py`.
- Infraestructura: `kernel/core/admin.c`, `kernel/net/network.c`,
  `kernel/drivers/network/netstack.c`, `kernel/api/public_api.c`,
  `kernel/exec/elf_loader.c`, sus cabeceras y `bleskernos_net_counters.h`.
- Pruebas: `tests/lan/` y las pruebas específicas de protocolo, perfiles,
  contadores y cola UDP en `tests/kernel/`.
