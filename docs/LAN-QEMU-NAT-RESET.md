# Conexiones LAN reiniciadas por NAT de QEMU

## Diagnóstico

Con dos VM E1000 en el mismo hub QEMU, una de ellas conectada también al
backend `-netdev user`, el descubrimiento y ARP funcionaban, pero una
conexión BKFS podía cerrarse antes de intercambiar datos. La captura reprodujo
un SYN, un SYN-ACK y luego un RST con la dirección IPv4 del cliente y la
dirección MAC del NAT. El backend NAT estaba conectado al mismo medio y vio el
SYN-ACK de la comunicación entre las dos VM. El panel podía indicar servicio
activo porque el proceso y su socket de escucha estaban activos: eso no
garantizaba la conexión TCP extremo a extremo.

La pila comprueba ahora los RST TCP de pares directamente conectados frente a
una entrada ARP vigente y descarta los que llegan desde otra MAC. También
valida la secuencia del RST, o su ACK durante SYN-SENT. No se exige una
coincidencia de MAC para destinos en otras subredes ni cuando no hay entrada
ARP vigente. Esta comprobación ayuda en esta topología; ARP puede cambiar o
suplantarse y no es autenticación criptográfica. Los cortafuegos que inyectan
un RST desde una MAC distinta para un vecino directo pueden verse afectados.

## Resultado y límites

La reproducción usó dos VM en QEMU TCG, E1000, cuatro CPU virtuales, una LAN
mediante socket y un hub unido al NAT. Antes del cambio, la captura mostraba
el RST del NAT y fallaba el primer mensaje BKFS; después se completaron la
exploración y la transferencia y se repitieron tras reiniciar. Las pruebas
gráficas también completaron descarga, subida y exploración en esa topología.
Las pruebas de ARP, ventana TCP y DHCP/DNS con dos VM pasaron. Este diagnóstico reproduce la
topología observada en el equipo del usuario, pero no sustituye una prueba en
sus VM abiertas ni demuestra conectividad en la Acer física.

## Imagen e instrucciones

Se generó `build/lan-e1000-hub-fix.img` a partir de una copia de la imagen
de validación, sin modificar la anterior. SHA-256:
`8d01ecf2d3e3778604cb058b0af84e4dab06e9935858f100ca459f21dcfaf738`.
BFS4 se verificó antes y después de copiarla y la imagen arrancó en QEMU.

Para probarla, cierre las dos VM cuando desee, sustituya la ruta de imagen en
ambos comandos por la imagen nueva y vuelva a arrancarlas. Con `-snapshot`
QEMU descarta los cambios al cerrar: será necesario volver a configurar los
recursos compartidos. Para conservarlos, cree dos copias independientes de
la imagen y use una para cada VM sin `-snapshot`. No abra la misma imagen
de escritura simultáneamente en dos VM.

Como alternativa sin el cambio, una LAN aislada sin el backend NAT en el
mismo hub evita este RST, pero no ofrece Internet por sí sola.
