# Dell C600: alternativa VP3 al blanqueo durante cambios de modo

## Estado y alcance

El usuario confirma que LCDSEQ2 sigue produciendo el blanqueo y que su panel
admite como máximo 1400×1050. No hay un registro nuevo de esa prueba.
`ATI_LOG.txt` sigue siendo el arranque anterior: BIOS 800×600×32, Mobility M3
`1002:4c46`, VRAM de 8 MiB y tabla de panel M3 de 1400×1050. No contiene una
transición fallida que permita identificar el registro causante.

**Actualización del 29 de octubre de 2026:** el usuario informa que el problema
quedó resuelto con la candidata VP3 y que puede bajar y subir la resolución
correctamente, con resultado perfecto. Es validación comunicada desde la Dell;
no se aportó un log nuevo ni se especificaron modos, profundidad o repeticiones.
El detalle se conserva en `build/ati-viewport-2026-10-29/user-validation.json`.

VP3 evita el cambio físico de modo en caliente. Este resultado valida la
alternativa de escritorios lógicos; el modeset físico nativo sigue sin validarse.
La nueva imagen pide a la BIOS 1400×1050 antes de entrar al kernel. Si la BIOS
lo entrega y el framebuffer pasa las validaciones, los cambios posteriores
modifican el tamaño del escritorio dentro de ese framebuffer fijo. Los tamaños
menores se muestran centrados, con bordes negros y sin ampliar la imagen.
Se conserva la profundidad de color que eligió la BIOS.

Si el firmware no ofrece el modo nativo, se intenta 800×600 y después el
fallback histórico 640×480×8. En ese caso VP3 no habilita escritorios alternativos:
se conserva el bloqueo de los cambios físicos de LCD. El máximo admitido por
el panel no garantiza que su BIOS publique ese modo mediante VBE.

## Cambios por impacto y riesgo

| Prioridad | Cambio y funciones | Impacto esperado | Riesgo / dificultad |
|---|---|---|---|
| 1 | `ati_rage128_dvr.c`: `r128_viewport_init`, `r128_viewport_layout`, `r128_set_viewport`, despacho en `r128_set_mode` y `r128_list_modes` | Evitar la transición de señal asociada al fallo. Mantener PLL, LVDS, sincronismos, escalado y pitch físicos. | Medio: alternativa nueva sin prueba en la ATI física. Dificultad media. |
| 2 | `r128_visible_end`, consumidores de staging/overlay y reserva publicada por `r128_bridge_reserved_vram_end` | Impedir que los bordes aún leídos por el LCD sean reutilizados como VRAM libre al achicar el escritorio. La reserva llega también al asignador 3D existente. | Bajo a medio; reduce VRAM disponible deliberadamente. Dificultad baja. |
| 3 | `boot/stage2.asm`: `find_vbe_oem_exact`, integración opcional en `find_vbe_mode_exact` y fallback 800×600 | Encontrar modos OEM que no estén en la tabla fija de números VBE. Facilita que la BIOS configure el panel nativo. | Medio: depende de la BIOS. Acotado a este perfil mediante `VBE_OEM_MODELIST=1`. Dificultad media. |
| 4 | `r128_cursor_move`, `r128_overlay_put_locked` | Traducir coordenadas lógicas a la posición física del escritorio centrado. Reservar el framebuffer físico antes del video. | Medio para overlay por falta de hardware. Dificultad baja. |

La ruta normal de compilación conserva `R128_FIXED_SCANOUT_VIEWPORT=0`.
La candidata usa ese flag en 1 y exige `R128_LCD_FIRMWARE_ONLY=1` para que un
fallo de inicialización no termine recurriendo al modeset físico experimental.
No se cambió el kernel empaquetado, Vision ni los otros drivers de la imagen.

## Invariantes y límites

- Sólo se aceptan tamaños del catálogo que entren en el framebuffer BIOS y
  mantengan sus bits por píxel. Una solicitud como 1024×800 se rechaza.
- El comienzo de cada escritorio respeta la alineación de 32 bytes de ATI.
  El centrado puede desplazarse unos píxeles para satisfacer esa alineación.
- Antes de limpiar la imagen se toma el bloqueo compartido 2D/3D y se espera
  al motor, incluso si el indicador local de actividad está despejado.
- Se detienen overlay y cursor. La única modificación del control CRTC en la
  transición es retirar el bit de habilitación del cursor; no cambia la señal.
- El borrado del framebuffer físico crea los bordes negros una vez por cambio.
  Las presentaciones normales usan el ancho y alto lógicos con pitch físico.
- Si no se puede reconstruir el contexto 2D, la transición lógica continúa con
  presentación por CPU, conservando la señal BIOS. Si falla el drenaje previo,
  se rechaza antes de limpiar o publicar el nuevo tamaño.
- El driver no sintetiza timings LCD ni deduce una reparación LVDS del máximo
  1400×1050 informado por el usuario.

Con pitch 5600, el scanout 1400×1050×32 ocupa 5.880.000 bytes, aunque el
escritorio lógico sea 800×600. Esos bytes siguen reservados en los 8 MiB de
VRAM. Las tiras de staging de 128 filas requieren otros 716.800 bytes: el
espacio para 3D queda limitado y no aumenta simplemente al achicar el escritorio.

En RAM, un buffer lógico de 32 bits pasa de 5.880.000 bytes a 3.145.728 en
1024×768 o 1.920.000 en 800×600. También disminuyen los píxeles a componer y
subir. Son diferencias calculadas, no mediciones de FPS ni garantía de una
aceleración proporcional. La señal física y su consumo de ancho de banda
permanecen iguales.

## Evidencia, antecedentes e incertidumbres

Confirmado por código: la búsqueda anterior de Stage2 consultaba solamente
`vbe_mode_candidates`; no recorría `VideoModePtr` de la BIOS. Confirmado en
pruebas: el nuevo recorrido encuentra un número OEM fuera de esa tabla y
termina ante datos inválidos. Esto no demuestra que la BIOS concreta de la
Dell publique 1400×1050.

En la comparación de imágenes con VGA estándar de QEMU, el perfil que pedía
1400×1050 antes de esta ampliación terminaba en 640×480×8. Con la búsqueda OEM
se obtiene 1400×1050×32, pitch 5600; también ocurrió con WHPX. Es evidencia
medida de un modo omitido por la tabla fija en ese firmware emulado, no una
medición de la BIOS de la Dell.

La búsqueda opcional consulta VBE 4F00/4F01, valida firma y versión, limita el
recorrido a 512 entradas y comprueba el puntero lineal bajo 1 MiB. Preserva
registros generales y segmentos frente a BIOS que los alteran. La consulta de
modos anunciados también aparece en el [cargador VESA de Linux](https://github.com/torvalds/linux/blob/master/arch/x86/boot/video-vesa.c).
No se copiaron bloques de esa implementación.

Existe un [reporte primario de 2002 sobre un Dell Inspiron 4000, M3 de 8 MB y
panel 1400×1050](https://lkml.indiana.edu/hypermail/linux/kernel/0205.0/0608.html)
con corrupción y cambios de color que progresan por la pantalla al manipular
modos. Un [autor de un driver para C600 en 2004](https://lkml.iu.edu/0401.2/1656.html)
señaló limitaciones del soporte de paneles planos del driver disponible entonces.
Estos antecedentes justifican revisar la ruta LCD, pero no identifican la causa
de este fallo ni aportan una corrección que se pueda trasladar automáticamente.

Siguen siendo hipótesis la selección incorrecta del reloj/controlador activo,
timings expandidos de la BIOS y particularidades de secuenciación LVDS. El log
disponible no permite elegir entre ellas. La prueba del usuario descarta
considerar LCDSEQ2 una solución confirmada.

## Pruebas reproducibles

Desde WSL, en la raíz del proyecto:

```sh
python3 build/ati-viewport-2026-10-29/build_and_test.py
```

Este script registra 13 suites y compila ambos drivers para Pentium III:

- `test_ati_viewport.py`: 60 transiciones/presentaciones reales del código C,
  incluyendo recorridos ascendentes y descendentes repetidos, a
  8/16/32 bits, bordes y pitch, lista de modos, cursor, overlay, límites de VRAM,
  rechazo sin escritura y fallback CPU. MMIO simulado rechaza modificaciones
  de los registros de señal, CRTC y reloj protegidos. ASan y UBSan activos.
- `test_ati_tiles.py`: presentación por GPU diferida simulada, incluyendo diez
  escritorios centrados a 16/32 bits; verifica que las tiras y la reserva 3D
  queden fuera de toda la imagen física y no alteren sus bordes.
- `test_stage2_oem_modes.py`: ejecuta el ensamblador de producción en modo real
  de QEMU contra una BIOS simulada que altera registros. Prueba número OEM,
  firma/status/atributos/planos/layout inválidos, tope de 512 entradas, puntero
  fuera de rango, cruce de 64 KiB y profundidades 8/16/32.
- Las otras suites verifican modos anteriores, rollback, secuencia LCD, pitch,
  copias CPU, ROM, RGB565, espera del reloj, USB, perfiles de Stage2, presentación
  de color y envío de comandos 3D. El perfil normal de Stage2 se compara byte
  por byte con la compilación previa.

Arranque y aplicaciones en copia descartable:

```sh
python3 tests/kernel/run_ram_smoke.py \
  --base build/ati-viewport-2026-10-29/bleskernos-ata-ati-viewport3-1400.img \
  --installed --smoke --ram 256 --vga std --cpu pentium3 --accel tcg \
  --out build/ati-viewport-2026-10-29/qemu-oem
```

WHPX desde PowerShell:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/platform/test_windows_whpx.ps1 -Image build/ati-viewport-2026-10-29/bleskernos-ata-ati-viewport3-1400.img -Out build/ati-viewport-2026-10-29/whpx-oem -CPUs 1 -Video std -TimeoutSeconds 120
```

Estas dos pruebas usan VGA estándar emulada: verifican empaquetado, arranque y
regresión del sistema, sin validar LVDS ni la ATI física. Los resultados finales
están en `build/ati-viewport-2026-10-29/summary.json`; no confundirlos con las
pruebas `qemu/` y `whpx/` previas a ampliar la búsqueda OEM.

En la Dell, comprobar primero que aparezca `[ATIR128:VIEWPORT] VP3 ready`
con `physical=1400x1050`. Después repetir diez veces
1400×1050 → 1024×768 → 800×600 → 640×480 → 1400×1050, manteniendo la misma
profundidad. Esperar diez segundos por tamaño, mover una ventana y recorrer
las esquinas con el cursor. Los bordes negros son esperados. Comparar el mismo
trabajo y la misma profundidad al medir CPU, tiempos de presentación o FPS;
no mezclar este cambio de geometría con una optimización de renderizado.

Si sólo aparece `VP3 inactivo`, no hay evidencia de un cambio lógico activo:
la imagen mantuvo el modo BIOS y bloqueó los cambios físicos. Para un eventual
registro posterior, `savecom1 /ATI_VP3.TXT` guarda las marcas de esta variante.

La generación de imágenes conserva el origen y comprueba BFS4, kernel, Stage2
y driver instalado tanto en ATA como en USB. No escribe dispositivos físicos.

Resultado final: pasaron las 13 suites, el arranque WHPX y la prueba de
aplicaciones con Pentium III emulado y 256 MiB. En esta última pasaron las
profundidades VESA 8/16/24/32, con 154.840 KiB libres en la muestra de reposo
del escenario automatizado. Esa cifra incluye su carga de prueba y no mide la
Dell. La captura `qemu-oem/256m-std-smoke-before/desktop.png` muestra el escritorio
completo de 1400×1050 después de la prueba, sin particiones ni bandas visibles.
Posteriormente, el usuario confirmó en su Dell que bajar y subir la resolución
funciona correctamente con VP3. Esta confirmación corresponde al cambio de
tamaño lógico; no extiende la validación al modeset físico experimental.
