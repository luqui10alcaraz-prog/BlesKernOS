# ATI_LOG.txt: análisis y candidata LCDSEQ2

Actualización: el usuario probó LCDSEQ2 y confirmó que el blanqueo persiste.
La secuencia descrita aquí no es una solución confirmada para su Dell.
La siguiente alternativa y sus límites se documentan en
[ATI_VIEWPORT_2026-10-29.md](ATI_VIEWPORT_2026-10-29.md).

## Evidencia del equipo

Log aportado: `ATI_LOG.txt`, 12477 bytes, SHA-256
`ad4b4416616897c5a017a07ecfa4fb4b4e2eabcbde343022dd25eb88c82801fa`.
Se conserva copia en `build/ati-lcdseq-2026-10-29/ATI_LOG.txt`.

| Dato | Evidencia del log | Conclusión |
|---|---|---|
| Adaptador | PCI `1002:4c46`, BAR0 `f8000000`, MMIO `fdffc000` | Mobility M3; el backend elegido es ATI, no VESA genérico. |
| Arranque | BIOS LFB `800x600x32`, pitch `3200`; pitch ATI `100` | Bytes por línea y grupos de ocho píxeles son coherentes en el arranque estable. |
| VRAM | `8192 KiB` | El framebuffer inicial ocupa 1920000 bytes; caben staging y cursor. |
| Panel | Tabla VBIOS M3 encontrada en `e920`, informa `1400x1050` | Es la información de la ROM, no una medición/EDID que confirme el panel físico. No se sustituye arbitrariamente por 1024x768. |
| Memoria | 256 MiB; unos 167567 KiB libres al quedar ocioso | No hay evidencia de agotamiento de RAM en este registro. |
| Medio raíz | `usb0`, partición MBR tipo `83`, LBA 2048 | El sistema de este arranque se cargó desde USB. El fallo de montaje de ATA es otro asunto. |
| Driver | `ati_rage128_mobility`, `modeset=estandar a profundidad nativa`, sin `FWLOCK1` | El registro corresponde a la ruta con modeset nativo, no a la variante que lo bloquea. |
| Fallo solicitado | No contiene `[GFX:MODE]` ni una transición de resolución | Este TXT llega hasta el guardado desde la consola. No permite atribuir el blanqueo a una instrucción inválida ni identificar el primer registro que lo provoca. |

## Diferencias confirmadas mediante código

Las siguientes correcciones afectan a `kernel/drivers/graphics/ati_rage128_dvr.c`.
Son defectos/omisiones de la implementación; todavía no está confirmado que uno
de ellos sea la causa suficiente del blanqueo físico.

1. **Secuencia LVDS/DFP mezclada.** `r128_program_panel_scaler()` aplicaba al
   LCD LVDS la transformación de `FP_GEN_CNTL` correspondiente a TMDS/DFP y
   reescribía `LVDS_GEN_CNTL` con los bits de encendido guardados durante una
   transición aún incompleta. Ahora conserva ese control en LVDS, no repone
   alimentación desde el escalador y mantiene separado el caso DFP.
2. **Panel encendido durante cambios de reloj.** `r128_set_mode()` sólo
   deshabilitaba CRTC. Se agregó `r128_panel_prepare()` para suspender señal y
   backlight antes de cambiar el modo, y `r128_panel_enable()` para restablecer
   señal, esperar y luego restablecer backlight. Se conserva el resto de bits.
3. **Esperas por iteraciones y PLL dormido.** `r128_program_pll()` usaba 500000
   instrucciones PAUSE y no retiraba explícitamente `PPLL_SLEEP`. Ahora despeja
   ese bit y espera al menos 5 ms con el PIT. `r128_mode_wait_ms()` redondea por
   fase del tick, soporta wrap y rechaza un temporizador detenido con un límite
   de iteraciones sin progreso. A 100 Hz la espera puede ser mayor que 5 ms.
   El retardo del panel se obtiene de su tabla BIOS (+56), con fallback 200 ms.
4. **Orden de restauración.** `r128_restore_display()` elegía el divisor
   guardado después de volver a habilitar la pantalla, e ignoraba un fallo de
   commit PLL. Ahora selecciona el divisor con la salida bloqueada, verifica el
   commit y aplica la secuencia del panel. Si la restauración falla, se informa
   y no se reinicia la aceleración ni el overlay con un estado desconocido.
5. **Ruta de salida no implementada.** `r128_output_route_supported()` rechaza
   CRTC2/P2PLL y el caso panel conocido/ruta desconocida, antes de programar
   hardware. El catálogo presenta sólo el modo vigente en esos casos.

La comprobación del temporizador ocurre antes de tocar la pantalla. El orden
de aplicación es salida apagada → DDA/CRTC/RMX → PLL estable → motor 2D → CRTC
visible → señal LVDS → backlight. En la variante firmware-only, desactivar el
driver ya no reprograma innecesariamente el modo BIOS que nunca fue cambiado.

Se añadió la marca `[ATIR128:BOOT] LCDSEQ2` con LVDS, FPGEN, escalado, selector y
divisor PLL activo, reloj derivado, timings CRTC y retardo del panel. Son los
datos de ruta que faltan en el log recibido. La variante experimental se
identifica como `ati_m3_lcdseq2`.

## Referencias contrastadas

Se estudiaron las implementaciones abiertas, sin copiar bloques de código:

- [X11Libre r128_output.c](https://github.com/X11Libre/xf86-video-r128/blob/master/src/r128_output.c):
  preparación DPMS-off, separación de LVDS y DFP, commit DPMS-on.
- [X11Libre r128_driver.c](https://github.com/X11Libre/xf86-video-r128/blob/master/src/r128_driver.c):
  tabla M3, retardo BIOS, RMX y restauración escalonada de LVDS.
- [X11Libre r128_crtc.c](https://github.com/X11Libre/xf86-video-r128/blob/master/src/r128_crtc.c):
  orden de CRTC/DDA/PLL, retirar SLEEP y esperar 5 ms al reloj.
- [Linux aty128fb.c](https://github.com/torvalds/linux/blob/master/drivers/video/fbdev/aty/aty128fb.c):
  consulta adicional de las rutas de reloj/panel. No se incorpora código GPL.

## Imágenes y límites

`build/ati-lcdseq-2026-10-29/` contiene dos perfiles, con equivalentes ATA y USB:

| Sufijo | Comportamiento | Uso |
|---|---|---|
| `ati-lcdseq2-experimental.img` | Arranque BIOS 800x600; `R128_LCD_FIRMWARE_ONLY=0`; nueva secuencia nativa | Candidata para comprobar la corrección del cambio en caliente, todavía sin validar en la Dell. |
| `ati-lcdseq2-bios-1024.img` | Petición BIOS 1024x768; `R128_LCD_FIRMWARE_ONLY=1`; cambia resolución sólo al arrancar | Alternativa que conserva el bloqueo de cambios físicos durante la sesión. No es una reparación del modeset nativo. |

La BIOS puede rechazar esa petición y usar el fallback de Stage 2; el nombre
del perfil no garantiza que la Dell acepte la geometría solicitada.

El valor predeterminado del código continúa siendo firmware-only. En la
experimental sólo se exponen geometrías con timings BIOS compatibles, además
del modo vigente y profundidades admitidas. Los registros de modos expandidos
que no coinciden con la geometría solicitada siguen rechazándose: no se añadió
soporte especulativo de ese formato. Por eso 1024x768 puede no figurar en el
catálogo de la candidata. No hay soporte nuevo para CRTC2, ni promesa de que
funcione cada resolución de la ROM.

La hipótesis principal es la pérdida de señal LVDS durante la transición por
la combinación de control de salida y secuencia de reloj. También quedan
abiertas las rutas de BIOS con PLL secundario, timings expandidos y la validez
de los parámetros derivados de ROM. No se asume que el panel nativo sea XGA,
ni se escriben polaridades o divisores específicos de un modelo a ciegas.

El cambio sólo sustituye `ATIR128.DVR` en copias de imágenes previas. Kernel,
Stage 2, Vision y otros drivers se conservan. `images.json` registra hashes,
igualdad del área de arranque/kernel, comprobación BFS4 de ATA/USB y origen sin
cambios. No se escribieron dispositivos físicos ni se hicieron commits.

## Verificación reproducible

Diez suites host pasan, con ASan/UBSan en los harnesses C. La nueva
`tests/kernel/test_ati_lcd_sequence.py` ejecuta las funciones de producción y
comprueba timer detenido/wrap, retardo BIOS, LVDS frente a DFP, rechazo CRTC2
sin escrituras, orden señal/backlight y restauración sin reactivar un reloj
desconocido. Se ampliaron `test_ati_modeset.py` y `test_ati_clock_wait.py` para
las rutas nuevas y para que SLEEP se elimine y un timer detenido no toque PLL.
Las otras suites cubren framebuffer, profundidad, VRAM, staging, cursor,
transferencias PIO y ROM. Ambos drivers compilan para Pentium III sin imports
nuevos ni cambios de ABI.

```sh
python3 build/ati-lcdseq-2026-10-29/build_and_test.py
python3 build/ati-lcdseq-2026-10-29/package_images.py
```

El empaquetador se niega a sobrescribir imágenes. QEMU/WHPX con std-VGA sólo
sirven para comprobar arranque, contenido y regresiones generales. No emulan
la electrónica LVDS de esta ATI y no sustituyen la prueba física.

Se completaron dos verificaciones de integración: QEMU TCG/Pentium III,
256 MiB, std-VGA, perfil BIOS 1024, con RAMTEST y cambios 8/16/24/32 bpp en el
adaptador emulado; y Windows WHPX, 1 CPU, 256 MiB, std-VGA, candidata
experimental, hasta escritorio ocioso. En los logs se verificó el modo BIOS
inicial (1024 y 800, respectivamente), antes de las peticiones de prueba.
Resultados en `qemu-1024/` y `whpx-experimental/`.

## Prueba física siguiente

Arrancar la candidata experimental y guardar primero `savecom1 /ATI_BOOT.TXT`.
Extraer ese archivo con el lector Windows ya preparado. Su marca LCDSEQ2
identifica sin ambigüedad la versión y la ruta. Si 1024x768 figura en el panel,
probar ese modo una vez; si no figura, no forzarlo. Si el escritorio continúa
visible, guardar otro log con `savecom1 /ATI_MODE.TXT`. Si hay blanqueo, detener
la prueba y conservar el TXT previo; no insistir con otras resoluciones.

**Estado: corrección candidata implementada y probada en software. La
desaparición del blanqueo en el equipo real sigue pendiente de verificar.**
