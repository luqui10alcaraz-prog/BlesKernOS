# Servicios LAN de BlesKernOS

`LAND.BEX` es un proceso en espacio de usuario administrado por el gestor de
servicios. Se registra al detectar su ejecutable durante el montaje del
almacenamiento; el registro existente, incluido su ajuste de inicio
automático, se conserva. Se puede iniciar y detener desde Red en el Panel
de Control o desde el administrador de servicios. `LAND` anuncia el servicio
de archivos cuando `LANFILES.BEX` está disponible; las impresoras permanecen
deshabilitadas. La interfaz y el protocolo de archivos se describen en
[LAN-REPORT.md](LAN-REPORT.md) y [LAN-FILES-DRAFT.md](LAN-FILES-DRAFT.md).

La identidad y la visibilidad se guardan en `/SYSTEM/USER/CONFIG/LAN.INI`.
Sin archivo se usa `WORKGROUP` y un nombre generado a partir de la MAC; el
nombre, grupo y descripción se pueden cambiar. El servicio revisa el archivo
periódicamente. Al desactivar la visibilidad deja de emitir solicitudes y de
responder; todavía puede recibir anuncios de otros equipos. No se envían
contraseñas, archivos ni credenciales.

## Descubrimiento v1

El servicio usa UDP puerto 37291, broadcast limitado IPv4 para consultas y
respuestas unicast a la dirección de origen. Las consultas se envían como
máximo cada 30 segundos y las respuestas están limitadas a una por segundo.
Se añade un intervalo derivado de la MAC de hasta siete segundos para evitar
que equipos encendidos juntos envíen siempre al mismo tiempo. Las entradas
se identifican por MAC, se actualizan cuando cambian la IP o el
nombre y expiran tras 90 segundos. La tabla tiene un máximo de 24 equipos;
si está llena se conservan las entradas vigentes hasta que expiren.

El formato se define en `sdk/include/bleskernos_lan_protocol.h`. Contiene
magia `BKLN`, versión mayor y menor, tipo, dirección MAC, IPv4, bits de
servicios y longitudes seguidas de cadenas UTF-8. Los enteros multibyte del
protocolo usan orden de red. La recepción comprueba la versión mayor, el
tamaño exacto, las cadenas, el puerto, la dirección IPv4 declarada y que el
origen pertenezca a la subred configurada. No es un protocolo autenticado:
un equipo de la misma red puede suplantar un anuncio, por lo que no se debe
usar descubrimiento como prueba de identidad o autorización.

Las aplicaciones pueden incluir `bleskernos_lan_client.h` para leer una
instantánea versionada y solicitar una búsqueda. Una búsqueda sin dirección
utiliza broadcast; una dirección explícita se limita a la subred local. La
interfaz de solicitud es un buzón local de una entrada: dos solicitudes
simultáneas pueden sustituirse y el cliente puede volver a intentarlo. La
escritura confirma únicamente la entrega al buzón local y cada solicitud del
mismo proceso debe usar un `nonce` diferente. La
lectura comprueba que el servicio esté activo y que el PID del productor
coincida. El archivo se reemplaza mediante escritura temporal y renombrado.

## Límites actuales

- La infraestructura de dispositivos y varios controladores mantienen un
  solo adaptador activo. El panel no ofrece selección o desactivación que el
  kernel no pueda aplicar.
- Se muestran DNS primario y alternativo, configurables manualmente u
  obtenidos por DHCP. La velocidad y los contadores de error
  físicos no están disponibles en la interfaz común. Los contadores de bytes
  incluyen cabeceras Ethernet y se reinician con el adaptador; son de 32 bits.
- UDP mantiene cuatro datagramas por socket y descarta los nuevos cuando la
  cola está llena. No hay garantía de entrega; los anuncios periódicos y la
  expiración permiten recuperarse de pérdidas.
- La pila no implementa el broadcast dirigido de subred. El descubrimiento
  utiliza `255.255.255.255` y no debe atravesar routers.

Las pruebas de host están en `tests/kernel/test_lan_protocol.c`,
`test_udp_queue.py` y `test_network_counters.py`. `tests/lan/run_two_vm.py`
crea copias desechables de una imagen BFS4 y conecta dos QEMU por un enlace
Ethernet local. Requiere compilar primero el kernel, `stage2.bin`,
`NETSTACK.DVR`, el panel, el servicio y `build/tests/lan/guest_combined.o`.
