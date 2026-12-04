# Mobility M3: contención del blanqueo y resolución configurada por BIOS

## Estado real

El usuario confirmó el blanqueo con `bleskernos-usb-ati-lcd-guard.img` y no puede
facilitar logs del equipo. Esa candidata no reparó el fallo. **La causa raíz del
modeset físico sigue abierta.** No hay prueba de una instrucción inválida de GPU
o CPU, y no se presenta esta revisión como reparación del cambio en caliente.

Existe un [reporte histórico de Linux en Mobility M3](https://lkml.indiana.edu/hypermail/linux/kernel/0205.0/0608.html)
con bandas/corrupción y transición a blanco. Es un antecedente del síntoma, no
evidencia de que el defecto de BlesKernOS sea idéntico. La secuencia de panel,
la ruta CRTC1/CRTC2 y el reloj real aún requieren evidencia física.

## Qué cambia

Se conserva la configuración que la BIOS deja al arrancar y se bloquean los
cambios nativos de geometría/profundidad de la M3 detectada. El bloqueo no
depende de que el VBIOS o los registros permitan reconocer la ruta LCD.
No se repinta ni reinicia el framebuffer periódicamente.

* `ati_rage128_dvr.c`: `R128_LCD_FIRMWARE_ONLY=1` por defecto;
  `r128_firmware_mode_only()` incluye la detección de la M3. `r128_list_modes()`
  expone sólo el modo actual. `r128_set_mode()` admite ese mismo modo sin
  programar hardware y rechaza otro antes de ejecutar su transacción de modo.
* No se retira la presentación acelerada normal, el cursor, las operaciones
  2D ni el soporte 3D. El backend gráfico se identifica como `ati_m3_fw_lock`
  y el arranque imprime `[ATIR128:BOOT] FWLOCK1` para distinguir la variante.
  El nombre del módulo/catálogo continúa siendo `ati_rage128_mobility`.
* El modeset nativo queda conservado detrás de
  `R128_LCD_FIRMWARE_ONLY=0` para desarrollo. **No es el valor usado en estas
  imágenes ni una opción recomendada para probar en la Dell ahora.**
* `boot/stage2.asm`: parámetros opcionales `VBE_BOOT_WIDTH` y
  `VBE_BOOT_HEIGHT`. Predeterminan 800×600. Una imagen específica puede pedir
  1024×768 mediante los servicios VBE de la BIOS, todavía en modo real.
  Conserva la consulta de modo, validación de framebuffer/pitch y fallbacks
  existentes. No se añade un thunk BIOS dentro del kernel.

Esta es una **contención temporal con una alternativa de arranque**. Se limita
también el cambio en caliente con un monitor externo conectado a la M3, porque
no se confía en la detección de la ruta de salida en este equipo. Los otros
drivers gráficos no se modifican. Wine/TinyX no se cambian, pero una aplicación
que solicite otro modo físico en la M3 recibirá un rechazo; no se declara que
ese escenario de pantalla completa haya pasado una prueba de compatibilidad.
Las conversiones de color que la GUI pueda hacer por software no requieren
reprogramar el panel.

## Imágenes

En `build/ati-firmware-boot-2026-10-29/`:

| Archivo USB | Petición inicial a la BIOS |
|---|---|
| `bleskernos-usb-ati-bios-800.img` | 800×600; misma selección automática anterior. |
| `bleskernos-usb-ati-bios-1024.img` | 1024×768 antes de iniciar el kernel. |

También se generaron los equivalentes ATA. El perfil 1024 intenta las
profundidades ya usadas por Stage 2: 32, 8 y 16 bpp. Si la BIOS no proporciona
un modo válido, conserva el fallback existente a 640×480×8; por tanto, el
nombre de la imagen no garantiza que el firmware acepte 1024.

Las imágenes parten de la candidata `lcd-guard` y sólo sustituyen el driver
ATI y, en el perfil 1024, Stage 2. Kernel y Vision son los componentes
congelados de la candidata previa. No se incorporan otros cambios pendientes
del árbol. El Stage 2 de 800×600 es idéntico byte a byte al anterior.

El kernel permanece con SHA-256
`fc3182335d6e1004e6af000b0d367f2d1625df9fec126fde44c7b0d1211d5437`.
Ambos Stage 2 se ensamblaron con sus 1717 sectores y checksum `88677149`.
Se verificaron BFS4, contenido del driver en ATA/USB, bytes kernel/Stage 2 y
hash sin cambios de la imagen origen. Ver `components.json` e `images.json`.
No se escribieron discos físicos, commits ni push; las imágenes entregadas
anteriormente se conservan.

Una primera compilación no distribuida queda en `intermediate/`; los archivos
de la raíz de este directorio son la revisión final, con bloqueo incluso si la
ruta LCD no puede identificarse. Los manifiestos distinguen ambos conjuntos.

## Validación y límites

* Nueve pruebas host pasan. Los harnesses C relevantes usan ASan/UBSan.
* La prueba de modeset cubre el valor predeterminado y la ruta de desarrollo:
  rechazo de geometría y profundidad sin escrituras de registros en el driver,
  conservación de `gfx_info`, retorno sin cambios para el modo actual, consulta
  del catálogo con cero capacidad y protección sin ROM/ruta LCD reconocibles.
* El test de Stage 2 ensambla el perfil predeterminado y el explícito 800×600,
  exige igualdad binaria, comprueba que 1024×768 cambia únicamente los cuatro
  bytes de las dos dimensiones y rechaza dimensiones fuera de límites.
* Driver compilado para i386/Pentium III, sin imports ni cambios de ABI nuevos.
  El kernel se conserva, sin cambiar scheduler, allocator o bibliotecas.
* Las carpetas `qemu-bios-1024/` y `whpx-1024/` contienen las verificaciones
  del perfil de arranque. Se comprueba el modo BIOS inicial en los logs, antes
  de que las pruebas de aplicaciones pidan otros modos.

QEMU/WHPX usan otro adaptador y no verifican la electrónica del LCD ATI. No se
declara una mejora física de FPS ni que la imagen 1024 haya pasado en la Dell.
Tampoco se modifica a ciegas alimentación LVDS, polaridades o divisores PLL.

Scripts reproducibles: `build_components.py`, `finalize_images.py`,
`package_images.py`, `run_tests.py`, `check_imports.py`; pruebas en
`tests/kernel/test_ati_modeset.py` y `test_stage2_boot_profile.py`.

## Uso en la Dell

Arrancar directamente la imagen `ati-bios-1024` para comprobar si la BIOS
puede dejar el escritorio estable a esa resolución. **No cambiar después la
resolución desde el escritorio:** en la M3 ahora sólo debe ofrecerse la
geometría física de arranque. La imagen `ati-bios-800` permite volver a la
selección inicial conocida.

El dato útil siguiente es simplemente si el arranque BIOS 1024 deja una imagen
estable y qué resolución muestra; no requiere provocar de nuevo el blanqueo
ni pegar logs. Si también falla ese arranque, volver al perfil 800 conservado;
no encadenar otros modos. El cambio en caliente queda pendiente de reparación,
con la ruta nativa aislada para continuar investigándolo.
