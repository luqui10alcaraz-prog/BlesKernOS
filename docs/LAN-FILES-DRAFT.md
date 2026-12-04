# BKFS 1.0: archivos compartidos en la LAN

El servicio `LANFILES.BEX` es un proceso de usuario que escucha TCP 37292 en
la red local configurada. LAND anuncia su disponibilidad. El servicio empieza
desactivado y solo atiende recursos que el usuario haya publicado y para los
que haya habilitado invitados expresamente. No hay autenticación protegida ni
cifrado: el acceso de invitados debe limitarse a una red de confianza. Los
anuncios no autentican a los equipos. No se transmiten contraseñas.

## Encuadre

Los enteros multibyte están en orden de red. Cada trama tiene cabecera de 16
bytes: `BKFS`, versión mayor y menor (un byte cada una), operación, cero
reservado, identificador no nulo de 32 bits y longitud del cuerpo de 32 bits.
El máximo del cuerpo es 4096 bytes. La respuesta conserva el identificador y
añade el bit 7 a la operación. Versiones mayores distintas, menores futuras,
campos reservados, cabeceras inválidas o longitudes excesivas se rechazan.
TCP es un flujo: se acumulan cabecera y cuerpo, sin asumir límites de paquete.
Se cierra una conexión con trama inválida o que agote el tiempo de espera.

Las respuestas comienzan con un byte de estado: 0 éxito, 1 petición inválida,
2 acceso denegado, 3 error de E/S y 4 límite. Las operaciones no reconocidas se
rechazan; deben asignarse números nuevos para ampliar el protocolo. Las
definiciones autoritativas están en `bleskernos_lan_files_protocol.h`.

El prefijo de ruta contiene longitud del recurso de un byte, longitud de ruta
relativa de dos bytes, nombre del recurso y ruta UTF-8. La ruta vacía denota la
raíz compartida. Se rechazan cadenas inválidas, `.` o `..`, componentes vacíos,
barras invertidas y dos puntos. El nombre del recurso admite hasta 31 bytes y la
ruta hasta 255. El servidor verifica de nuevo autorización y confinamiento en
cada operación; el parser no concede acceso por sí mismo.

## Operaciones

| Número | Operación | Cuerpo de petición y respuesta de éxito después del estado |
| --- | --- | --- |
| 1 | HELLO | Vacío; versión mayor y menor, un byte cada una. |
| 2 | SHARES | Vacío; cantidad de un byte, y por recurso longitud, nombre y flags de un byte. Solo incluye recursos con invitados. |
| 3 | LIST | Prefijo de ruta e índice de 32 bits; índice siguiente, cantidad de un byte y entradas con longitud, nombre, tipo, atributos y tamaño de 32 bits. Una página vacía indica fin. |
| 4 | READ | Prefijo, desplazamiento de 32 bits y cantidad de 16 bits; tamaño total de 32 bits y bloque. |
| 5 | WRITE | Prefijo de destino, tamaño de 32 bits y SHA-256 de 32 bytes; inicia una subida temporal. |
| 6, 7, 8 | MKDIR, RENAME, REMOVE | Prefijo; RENAME agrega un segundo prefijo del mismo recurso. |
| 9 | WRITE_CHUNK | Desplazamiento de 32 bits seguido del bloque; requiere orden consecutivo. |
| 10, 11 | WRITE_COMMIT, WRITE_CANCEL | Cuerpo vacío; publican o descartan la subida en curso. |
| 12 | HASH | Prefijo de archivo; tamaño de 32 bits y SHA-256 de 32 bytes. |

READ devuelve un bloque vacío cuando el desplazamiento está en o después del
fin del archivo, junto con su tamaño total. Los servidores anteriores pueden
devolver error si el desplazamiento supera el tamaño; los clientes que deban
interoperar con ellos pueden evitar la lectura cuando ya conocen ese tamaño.

Las subidas son por bloques y se verifican antes de publicar el archivo. Se
crea un temporal exclusivo en el mismo directorio y se publica sin sustituir
un destino existente. Cancelación, error de integridad o desconexión descartan
el temporal cuando sigue siendo el mismo archivo; nunca se elimina el destino
anterior. Las descargas aplican la misma estrategia local. El límite de tamaño
del protocolo es 2 GiB menos un byte por los desplazamientos firmados del VFS.
El servicio no reserva el archivo completo, pero el VFS usa una caché propia:
en BFS4 conmuta a escritura por bloques al superar su umbral de 1 u 8 MiB,
según la RAM; en FAT la escritura usa una caché de hasta 64 MiB y archivos
mayores pueden fallar. La disponibilidad real de memoria puede imponer un
límite menor. SHA-256
detecta corrupción, pero no autentica al emisor ni protege frente a un atacante
de red. No se soporta sobrescritura ni reanudación.

## API y confinamiento

`sdk/include/bleskernos_lan_files_client.h` ofrece llamadas de cliente para
conectar, enumerar recursos y páginas, leer, calcular hash, subir y modificar
directorios. `bleskernos_lan_files_protocol.h` contiene el encuadre acotado y
`bleskernos_lan_files_ops.h` valida rutas; las estructuras de recursos y su
persistencia están en `bleskernos_lan_shares*.h`. Los accesos directos `.LAN`
usan `bleskernos_lan_shortcut.h`: guardan IP y ruta, nunca credenciales ni
autoridad. Al abrirlos se vuelven a comprobar red y permisos.

El servidor fija la identidad del directorio publicado con `bk_file_anchor_open`
y usa las operaciones `*_anchored` de `bleskernos_api.h`. El VFS rechaza
enlaces simbólicos, rutas de escape y la publicación de una raíz de volumen.
No sustituye la autorización que debe hacer el servicio. Si se cambia la ruta
local de una publicación, debe revisarse su configuración; tras reiniciar el
servicio se vuelve a anclar la ruta configurada. Las llamadas nuevas de VFS
están disponibles en x86, no implementadas en ARM. FAT y BFS4 enumeran páginas
sin cargar todo el directorio; otros sistemas tienen límites propios.
