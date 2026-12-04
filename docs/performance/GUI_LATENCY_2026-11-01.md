# Menú Inicio y ventanas: medición y correcciones

## Resultado y alcance

Se comparó la imagen `gui-gpu2-2026-11-01` con la nueva imagen
`gui-responsive-2026-11-01`, en QEMU **nativo de Windows**, WHPX, dos CPU,
256 MiB y resolución 1400 × 1050. Se ejecutaron dos comparaciones secuenciales,
con 32 movimientos por escenario, sin ejecutar simultáneamente las VM medidas.

Aunque se solicitó `virtio-gpu-gl-pci`, **el driver activo fue VESA**:
el host informó `Unable to create OpenGL context >= 3.0` y
`virgl could not be initialized: 22`. Los resultados siguientes son de esa
ruta de respaldo. No constituyen mediciones de VirGL activo ni de la Dell.

Criterio utilizado: percentil 95 menor a 50 ms al recorrer menús, sin espera
agotada y sin repintados completos provocados por cada hover; apertura del
explorador y registro de un cuadro en menos de un segundo. La imagen nueva
cumplió esos criterios en ambos recorridos medidos. No implica que todos los
cuadros queden por debajo de 50 ms: hubo máximos aislados de hasta 76,7 ms.

Última repetición con la misma herramienta:

| Escenario | Mediana anterior | Mediana nueva | p95 anterior | p95 nuevo | Cuadros completos anterior → nuevo |
|---|---:|---:|---:|---:|---:|
| Menú, sin ventanas | 127,2 ms | 19,4 ms | 153,0 ms | 29,0 ms | 26 → 0 |
| Menú, con ventanas | 132,9 ms | 19,4 ms | 183,6 ms | 33,0 ms | 30 → 0 |

La comparación previa produjo medianas de 126 ms frente a 32–34 ms y p95 de
142 ms frente a 35–43 ms. Ambos escenarios tuvieron cero esperas agotadas.
La apertura del explorador, desde enviar Enter en Ejecutar hasta registrar la
ventana y observar un cuadro GUI completado, pasó de **491,2 a 426,0 ms** en la
última repetición. Esta medida no asegura que haya terminado todo trabajo de
carga en segundo plano.

El perfilador del invitado informó aproximadamente 27–30 ms medios por cuadro
en las ejecuciones anteriores y 3–4 ms en las nuevas. Son promedios acumulados
del invitado, incluyen intervalos distintos de reposo/actividad y no son una
comparación exclusiva de cuadros con contenido. La evidencia principal es la
misma secuencia automatizada y la desaparición del repintado completo redundante.

## Problemas confirmados y cambios

1. **Repintado completo posterior a cada pedido atendido.**
   `vision_engine_step()` guardaba la generación tomada antes de despachar
   eventos. Un evento solicitaba pintar, se atendía su daño, y en la siguiente
   vuelta su generación todavía parecía nueva. Como el daño ya estaba limpio,
   `gui_desktop_invalidate_all()` añadía otro cuadro completo.
   Ahora se toma `bk_vision_paint_generation()` justo antes de pintar. Los pedidos
   que llegan durante la pintura permanecen pendientes. El getter pertenece a
   la API privada de Vision y exige un frame de su propietario.

2. **Expansión del daño a todos los popups abiertos.**
   `gui_program_prepare_paint()` unía los menús anteriores al clip, y
   `deskmanager_paint()` añadía todos los menús actuales. Una fila resaltada
   volvía a repintar la jerarquía completa. Se conserva el clip para geometría
   estable y sólo se añaden popups nuevos, retirados o movidos. Ambas mitades
   del cambio se preservan para restaurar el fondo al cerrar o mover un menú.

3. **Transferencias pequeñas repetidas en GPU virtual.**
   El compositor usaba las capas de 128 × 128 para cualquier escritorio ordinario.
   Ahora esa estrategia se limita al camino de scanout nativo de las GPU
   limitadas. VirtIO/VMware conservan fondo y overlay como texturas completas y
   actualizan sus regiones modificadas. La transformación respeta el origen
   del rectángulo fuente al presentar daño que no comienza en (0,0).
   Este cambio pasó pruebas de funciones reales con backend simulado; su
   rendimiento con VirGL activo queda pendiente de una sesión que inicialice GL.

Archivos principales: `system/services/vision_engine.c`, `gui/gui.c`,
`kernel/include/api.h`, `kernel/exec/elf_loader.c`, `gui/desktop.c`,
`system/desktop/deskmanager.c` y `gui/gpu_compositor.c`.

## Evidencia y reproducción

`tools/benchmark_desktop_latency.py` crea una copia privada de la imagen,
instala `tests/userland/desktop_latency_probe.c`, desactiva el salvapantallas en
esa copia y ejecuta QEMU con `-snapshot`. No modifica la imagen original.
No utiliza GDB: WHPX no admite el gdbstub de este QEMU. Los símbolos del kernel
se consultan con `nm` en WSL; la VM medida se ejecuta en Windows con WHPX.

La latencia se mide con `perf_counter` desde enviar movimiento por QMP hasta
observar un cambio del contador de cuadros GUI. Incluye el coste de comandos y
sondeo; puede observar un cuadro intermedio de un movimiento con varios paquetes.
**No mide latencia de pantalla física ni FPS sostenidos de animación.**

```powershell
py -3 tools/benchmark_desktop_latency.py --image build/gui-responsive-2026-11-01/bleskernos-ata-responsive.img --kernel-elf build/gui-responsive-2026-11-01/kernel/kernel.elf --out build/gui-latency-local --samples 32
```

La salida debe ser un directorio nuevo. Los resultados conservados están en:

- `build/gui-latency-2026-11-01/baseline-corrected-timer/`
- `build/gui-latency-2026-11-01/candidate/`
- `build/gui-latency-2026-11-01/baseline-repeat/`
- `build/gui-latency-2026-11-01/candidate-repeat/`

Cada ejecución conserva entradas, comandos, logs COM1/QEMU, estadísticas y las
capturas que admite el backend. Se inspeccionó la captura del menú con dos
ventanas: jerarquía, resaltado y composición visibles correctamente.

Pruebas de código ejecutadas:

- `tests/kernel/test_vision_engine_pacing.py`: cadencia, reconocimiento del pedido
  atendido y conservación de pedidos recibidos durante la pintura.
- `tests/graphics/test_shell_popup_damage.py`: clip estable y restauración al
  abrir/cerrar/mover popups, con límites en los metadatos.
- `tests/graphics/test_gpu_incremental_capture.py`: captura parcial, caché de
  ventanas/bloques y capas residentes con transferencia parcial y origen correcto.
- `tests/graphics/test_gui_damage_raster.py`: 12.000 comparaciones de píxeles.
- `tests/kernel/test_window_invalidation.py`: daño que llega durante un cuadro.

Kernel, Vision y ambos drivers heredados compilaron; se verificaron los sistemas
BFS4 de las imágenes nuevas. Se requiere el kernel nuevo junto a Vision por la
API privada añadida. No se cambió la secuencia LCD ni se hicieron commits.
