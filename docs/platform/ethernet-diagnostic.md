# Diagnóstico Ethernet: TravelMate 250

La imagen de diagnóstico es una copia independiente de una imagen BFS4 de
base. Puede contener su configuración y archivos: no publicarla sin revisarlos.
No sustituye una instalación ni debe escribirse sobre un disco con datos.
El arranque desde USB o adaptador IDE depende del firmware y del medio físico;
no está validado en esta TravelMate. No confundir la imagen de disco con un ISO.

## Prueba en el portátil

Conectar Ethernet a un puerto activo con DHCP y anotar el estado de sus luces.
Arrancar la imagen desde un medio de prueba independiente y abrir la terminal.
Ejecutar, en este orden:

```text
pci
net diag
net dhcp
net diag
net info
net test example.com
net diag
savecom1 /usb0/ETHDIAG.TXT
```

La ruta `/usb0` requiere una unidad USB montada y escribible; comprobar su
nombre en el sistema antes de guardar. También se puede guardar en un volumen
escribible del sistema y copiar el archivo posteriormente. `savecom1` guarda
una instantánea limitada del registro: si informa pérdida de datos, repetir la
prueba y guardar inmediatamente después de `net diag` y `net dhcp`.

El log muestra PCI, BAR, comando, IRQ asignada, registros RTL8139, PHY,
direcciones y estados DMA, errores RX y timeouts TX. Esta implementación usa
sondeo con IMR=0; no tiene contador de interrupciones atendidas. Las trazas
DHCP distinguen DISCOVER, OFFER, REQUEST y ACK, e indican tiempos en ticks y
fallos de envío. «queued» confirma entrega al controlador, no transmisión
eléctrica. Los estados TX de los cuatro slots ayudan a determinar la finalización.
Mensajes simultáneos de distintos procesos pueden intercalarse en el log;
repetir `net dhcp` después del arranque ayuda a obtener una traza más legible.
Las trazas ARP y DNS identifican destino y resultado; `net test` comprueba ICMP
al gateway y DNS, además de pruebas de nivel superior. El registro puede
contener MAC, direcciones y nombres locales; revisarlo antes de compartirlo.

Para aislar DHCP, pedir al administrador una IPv4 libre, máscara, gateway y DNS
válidos para la red y probar:

```text
net static 192.168.1.123 255.255.255.0 192.168.1.1 192.168.1.1
net test example.com
net diag
savecom1 /usb0/ETHSTATIC.TXT
```

Las direcciones son solo un ejemplo: usar valores apropiados para la red. El
diagnóstico DNS registra cada servidor intentado; para comprobar el alternativo
configurar ambos en el panel y usar una red de prueba donde el primario no
responda y el alternativo sí. Una consulta resuelta por el primario no prueba
el alternativo. Una captura del tráfico del puerto del switch o de otro equipo
permite distinguir un envío fallido de una respuesta perdida.

## Hallazgos y límites

- El controlador verifica ahora que la activación PCI de E/S y bus mastering
  se refleje en el registro de comando, rechaza un BAR nulo o que desborde el
  espacio de E/S y detiene RX/TX antes de liberar DMA si falla el registro o
  la creación del sondeo. Estos son defectos verificables en las rutas de
  inicialización; no prueban que sean la causa en el portátil.
- Una prueba con dos VM reprodujo interferencia entre consultas ARP
  simultáneas: la caché anterior tenía una sola entrada global. La pila usa
  ahora una tabla acotada protegida, con una entrada por destino, expiración a
  los 60 segundos y limpieza al aplicar IPv4. Esto corrige la competencia observada en software; no acredita
  que sea la causa de la falta de conectividad del portátil.
- La familia TravelMate 240/250 figura con una RTL8139/810x en la guía de Acer;
  hay que confirmar ID, revisión y estado de la unidad real. El controlador
  no cambia por sí mismo el estado PCI de alimentación D3 a D0; PMCSR y PHY
  son hipótesis a comprobar con el registro físico.
- La pila y el dispositivo trabajan con DMA de heap mapeado por identidad en
  i386. QEMU no demuestra integridad DMA, temporización, autonegociación ni
  compatibilidad eléctrica en la placa física.
- El estado TX es una instantánea del hardware. Los contadores comunes de TX
  cuentan tramas aceptadas, no necesariamente enviadas con éxito. Los errores
  físicos RX/TX no disponibles se deben considerar desconocidos.
- No se ha observado este equipo físico en esta investigación; la causa real
  y la conectividad física permanecen pendientes de los registros y pruebas.

## Pruebas realizadas

La imagen `build/ethernet-diagnostic-v3.img` pasó la comprobación BFS4. En
QEMU, dos instancias RTL8139 superaron DHCP, ARP, DNS alternativo, ping,
TCP/UDP y descubrimiento, también después de reiniciar. Una instancia E1000
superó DHCP y ping con la misma pila. Los ensayos de host de la caché ARP,
DHCP, anillo RTL8139 y ventana TCP también pasaron. El ensayo RTL8139 aislado
con DHCP y ping usó la versión previa de la imagen con el mismo controlador;
la versión final se probó con las dos instancias RTL8139. Registros en
`tests/lan/evidence/two-vm-dhcp/` y `build/ethernet-diagnostic-evidence-v3/`.
Estas pruebas no son evidencia de funcionamiento en hardware físico.

Referencias: [guía de servicio Acer](https://www.opweb.de/pdf/acer--travelmate-250-series--service--ID11004.pdf),
[guía de programación Realtek RTL8139 A/B](https://www.cs.usfca.edu/~cruse/cs326f04/RTL8139_ProgrammersGuide.pdf)
y [controlador Linux 8139too](https://github.com/torvalds/linux/blob/master/drivers/net/ethernet/realtek/8139too.c).
Las referencias se usan para contraste; no se incorpora código de Linux.
