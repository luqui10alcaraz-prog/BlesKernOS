# Dell C600: repintado y latencia UHCI

El informe del equipo real mostro 9 FPS, repintados de hasta 190 ms y una
lectura USB de hasta 3,78 s. Presentar el framebuffer completo costo alrededor
de 24 ms; ese costo por si solo no explica la cadencia observada. La columna
`med` de la interfaz es mediana, no promedio. Las capturas no permiten atribuir
cada pausa a una funcion concreta ni estimar ancho de banda sostenido.

## Cambios

- Vision solicita los callbacks de ventanas sucias antes del plazo de
  presentacion. Antes, el mismo frame que debia presentar solicitaba el
  contenido para un frame posterior. La solicitud consume la invalidacion;
  nuevas invalidaciones durante el callback quedan pendientes. La publicacion
  y los cambios del cursor registran dano sin solicitar el pintor del fondo:
  repintarlo tambien activaba sondeos de archivos dentro de la composicion. Se mantienen
  los caminos sincronicos, de streaming, arrastre y RAM <=16 MiB.
- Las ventanas con contenido compacto ARGB intercambian el buffer publicado
  y el buffer de staging. Se elimina la copia completa al capturar cada
  callback. Solo se intercambian buffers completos, de igual geometria y
  pitch; las capturas antiguas, redimensionadas y RGB332 conservan su camino.
  El monitor habilita el modo compacto mediante la API existente.
- Los cursores del servicio Vision se cargan y decodifican en otro hilo. La
  consulta que ejecuta el compositor solo pide una carga y consulta el cache;
  usa la forma incorporada hasta que llegue el archivo. Una generacion avisa
  que hay que redibujar al publicar el cursor. Los archivos ausentes se
  recuerdan y no provocan lecturas repetidas. Antes esa lectura ocurria dentro
  del frame, con los dominios GUI/GFX tomados, y podia esperar el mutex del
  sistema de archivos durante escrituras de otros servicios.
- UHCI conserva la pausa de compatibilidad tras CBW, medida ahora con dos
  limites de frame USB (al menos 1 ms completo), evitando redondear una espera
  de 1 ms a un tick PIT de 10 ms. Se detecta un contador detenido.
- Las fases cortas y el retiro de TD consultan primero el reloj USB antes
  de dormir un tick PIT completo. Las esperas largas siguen cediendo CPU;
  no se acortan los dos frames de retiro. SYNCHRONIZE CACHE tiene un limite
  de estado de 10 s, separado del limite de 3 s para respuestas ordinarias:
  confirmar la escritura fisica puede tardar mas que transferir el comando.
- La arena bulk y el pool de TD permiten lotes de hasta 32 KiB (antes 8 KiB).
  El limite tambien respeta el paquete real del endpoint. Un cursor de
  asignacion evita recorrer todos los TD ocupados desde cero por paquete.
  Se conservan buffers DMA bajos, barreras, dos frames de retiro, deteccion de
  paquetes cortos, BOT/CSW, recuperacion y politica de cache de dispositivos.

No se alteran estructuras publicas de ventanas ni la ABI del benchmark.
La imagen incorpora el servicio Vision reconstruido, ademas del kernel y
los clientes LBS; cambiar solo el kernel dejaria fuera parte del arreglo.

## Validacion

Las pruebas de funciones reales con ASan/UBSan cubren propiedad y alternancia
de buffers, primera captura, conversion RGB332, geometria obsoleta, colas de
callbacks e invalidaciones nuevas. Cubren tambien consulta de cursor sin E/S,
publicacion, archivo ausente y carga fuera del frame; reloj UHCI, wrap,
contador detenido, capacidad y reutilizacion de 512 TD; transferencias bulk
con paquetes de 8/16/32/64 bytes, limites, paquetes cortos y errores.

Las pruebas de integracion usan discos privados en QEMU, CPU Pentium III y
un controlador PIIX4 UHCI con un dispositivo de 4030464 sectores de 512 bytes.
Verifican arranque, ambos formatos de ventana, movimiento, colores, escritura
y persistencia del TXT y 31 muestras por cada caso del benchmark. QEMU verifica
funcionalidad; sus FPS y latencias no predicen los de la Dell.

La primera integracion de estos cambios reprodujo una composicion de 3,62 s
con presentacion maxima de 18 ms y 41 escrituras USB en el intervalo. Una
traza separada identifico escrituras de eventos del servicio de administracion
y sondeos de archivos durante el repintado del escritorio. Eso motivo
conservar el cache del fondo y sacar la carga de cursores fuera del frame;
no se deshabilitaron el
journal ni la persistencia para esconder esas escrituras.

En dos arranques de desarrollo se reprodujo el timeout de 3 s al esperar
CSW durante la confirmacion del checkpoint inicial. El limite separado de
10 s para SYNCHRONIZE CACHE conserva la confirmacion del dispositivo y
no agrega una espera fija: termina al llegar el estado. Las confirmaciones
ordinarias mantienen su limite anterior.

La comprobacion pendiente en hardware es volver a ejecutar el benchmark en
la Dell con esta imagen y guardar `/PERFRESULT.TXT`. Comparar FPS, intervalos
de callbacks, espera al invalidar, composicion/presentacion y muestras USB.
No se afirma haber alcanzado 30 FPS ni eliminado todas las pausas del equipo
real sin esa medicion.

Referencia de diseno UHCI: [Linux, uhci-q.c](https://github.com/torvalds/linux/blob/master/drivers/usb/host/uhci-q.c),
especialmente la publicacion y el retiro de colas; no se copio su implementacion.

## Evidencia de la imagen final

- `build/dell-frame-usb-fix/test-summary.json`: resumen de verificaciones.
- `test-usb-verified/result.json` y `PERFRESULT.TXT`: 20 casos, 31 muestras
  por caso, cero casos fallidos y guardado persistente de 14648 bytes.
- `test-windows-verified/result.json` y `desktop.png`: dos ventanas, una
  antigua y una compacta, movimiento, colores y 196745 bytes persistentes.
- `image-verification.json` y `SHA256SUMS`: kernel, stage2 y payloads
  comprobados; arranque normal sin el programa de pruebas.

La ultima corrida USB emulada tuvo composicion maxima de 127532 us y frame
maximo de 409169 us. Todavia registro esperas al solicitar repintado de hasta
1350 ms e intervalos entre callbacks de hasta 1150 ms. Estos valores no son
una comparacion controlada con la Dell ni demuestran eliminar toda latencia;
se conservan en el TXT para no ocultar lo que resta medir.

Imagen para el pendrive de 2 GB:
`build/dell-frame-usb-fix/bleskernos-usb-dell-frame-usb-fix.img` (769 MiB).
