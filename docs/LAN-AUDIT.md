# Auditoría inicial: servicios LAN

Esta es la auditoría inicial, anterior a los cambios de servicios LAN. Las
limitaciones descritas abajo reflejan ese momento y algunas ya se ampliaron.
Para el diseño y las limitaciones actuales, consultar [LAN.md](LAN.md).

## Componentes reutilizables

- `kernel/drivers/network/netstack.c`: Ethernet, ARP, IPv4, ICMP, DHCP,
  DNS y sockets TCP/UDP. `255.255.255.255` se transmite como broadcast.
- `kernel/drivers/network/`: controladores Ethernet, entre ellos RTL8139,
  RTL8169, E1000 y PCnet.
- `system/control/network.c`: panel de perfiles DHCP/IP fija; aplica y guarda
  mediante `bk_network_profile_apply`.
- `kernel/core/admin.c`: persistencia de perfiles en `NETWORK.INI` y
  `NETWORK1.INI` a `NETWORK3.INI`, y gestión de servicios e inicio mediante
  `STARTUP.INI`.
- `sdk/include/bleskernos_api.h`: API de sockets, información de red y
  procesos que puede servir de base a un servicio en espacio de usuario.

## Limitaciones observadas

- `netdev_register` solo admite un dispositivo activo. La selección y
  habilitación independientes de varios adaptadores requiere ampliar la
  interfaz de dispositivos y los controladores; el panel no debe fingirlo.
- `net_info_t` expone MAC, enlace, IP, paquetes RX/TX y RX descartados, pero
  no velocidad, bytes ni contadores completos de errores. Si un controlador
  no proporciona el estado del enlace, se informa como activo por defecto.
- El panel actual no implementa las secciones de identificación, compartir
  ni servicio LAN; la aplicación del perfil y la consulta DNS pueden esperar
  varios segundos en el bucle del panel.
- UDP tiene un único datagrama pendiente por socket, que puede perder otros
  datagramas si el consumidor no los procesa a tiempo. Se reconoce el
  broadcast limitado, no el broadcast dirigido de subred.
- El perfil actual guarda una sola dirección DNS. El código de DHCP valida
  las cuatro cadenas IPv4 del formulario incluso cuando se selecciona DHCP.
- No se ha identificado en esta auditoría un servicio de descubrimiento LAN
  ni una interfaz pública para consultar sus vecinos.

## Trabajo pendiente para las fases 1 y 2

Definir y probar la persistencia de identidad y preferencias de servicio,
la aplicación asíncrona de configuraciones, las capacidades reales de cada
adaptador y un protocolo versionado con validación, límites y expiración de
vecinos. Integrar el ciclo de vida con el gestor de servicios existente y
ofrecer una interfaz entre procesos que no exponga recursos compartidos.
Las funciones de compartición deben permanecer deshabilitadas hasta que
exista una implementación real.

La validación requiere dos instalaciones independientes conectadas a la misma
Ethernet virtual, pruebas de paquetes inválidos y regresión de aplicaciones,
mediciones reales de recursos y pruebas posteriores en hardware físico.
