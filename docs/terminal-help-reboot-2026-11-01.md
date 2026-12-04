# Reinicio al ejecutar help: entrega de salida entre procesos

## Reproducción y causa

Se reprodujo con la imagen que el usuario confirmó fluida en la Dell:
`build/c600-2d-2026-11-01/bleskernos-ata-c600-2d-fixed.img`.
Terminal arranca correctamente; ejecutar `help` provoca excepciones privilegiadas
repetidas: `int=14`, `eip=0x60009c09`, `cr2=0x1`. Con `-no-reboot`, QEMU termina
en estado detenido, en vez de ocultar el fallo mediante un nuevo arranque.
Evidencia en `build/help-reboot-2026-11-01/before/` y `trace/`.

`vga_putchar` entregaba los caracteres directamente al callback registrado por
Terminal, incluso al escribir un hijo que sólo heredaba su `console_route`.
Ese callback usa bibliotecas LBS privadas del dueño. Ejecutarlo con el CR3 del
hijo no conserva esas direcciones: el volcado de la VM del fallo contiene el
catálogo de COMMAND.LBS en la dirección donde se intentaba ejecutar código.
El diagnóstico de la excepción volvía a pasar por el sink defectuoso y generaba
otra excepción, hasta agotar la pila y detener/reiniciar la máquina.

## Corrección

* `kernel/console/vga.c:vga_putchar`: un proceso distinto del dueño sólo
  escribe en un buzón del kernel. Se mantiene la salida COM1 existente.
* `vga_console_output_drain`: entrega al frontend exclusivamente desde el
  proceso registrado. Copia lotes cortos bajo spinlock y libera el lock antes
  de ejecutar callbacks o APIs gráficas.
* `kernel/api/api.c:bk_app_run_sync`: el padre drena mientras espera al hijo
  y una vez más al terminar, para conservar la salida final incluso si el
  hijo ya fue recogido. Las escrituras del dueño drenan antes su cola.
* `vga_clear` difiere también la limpieza solicitada por hijos. Registrar o
  retirar el sink descarta la cola anterior para no entregar texto obsoleto.

La cola está acotada a 64 KiB, sin asignaciones por carácter. Ante saturación,
se descarta el exceso de salida visual y se muestra un aviso; nunca se ejecuta
el callback en otro proceso para intentar vaciarla. No se retiene un spinlock
ni se espera al frontend dentro del productor. Es el mismo límite global de
una sola Terminal/sink de la implementación anterior.

## Validación

`tests/kernel/test_console_output_owner.py` ejecuta las funciones de producción
con ASan/UBSan: comprueba contexto de los callbacks, orden, limpieza diferida,
saturación acotada y descarte de cola al cambiar el sink. Pasó.

Se compiló un kernel aislado, preservando los productos previos. La imagen nueva
mantiene el filesystem, Vision y drivers de la versión 2D confirmada en la Dell;
sólo cambia el kernel y su stage2 con checksum correspondiente. BFS4 pasó en
ATA y USB. Hashes en `build/help-reboot-2026-11-01/images.json`.

Prueba real de Terminal con QEMU nativo Windows, WHPX, una CPU y 256 MiB:

```
py -3 tools/test_terminal_help.py --image build/help-reboot-2026-11-01/bleskernos-ata-c600-helpfix.img --out build/help-reboot-2026-11-01/after
```

Pasaron `help`, `help -a`, `help mem` y `echo HELP_SURVIVED`, sin excepciones,
sin reinicio y con salida visible en la ventana. Se inspeccionó la captura
`after/terminal.png`. El directorio de salida debe ser nuevo al repetir.
Falta confirmar esta corrección en la Dell física.

Imagen USB: `build/help-reboot-2026-11-01/bleskernos-usb-c600-helpfix.img`.
