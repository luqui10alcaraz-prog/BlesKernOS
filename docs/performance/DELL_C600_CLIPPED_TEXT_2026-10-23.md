# Dell C600: corrección del texto recortado de controles

23 de octubre de 2026. Referencia física actual: 14 FPS con dell-pipeline-fix,
confirmado por el usuario. Esta revisión implementa una optimización concreta;
no presupone que el texto sea el único cuello de botella.

## Defecto localizado y corrección

`gui_font_draw_string_clipped` llama a `gui_font_draw_string_scaled_clipped`
con escala 1. Esa función todavía recorría cada píxel encendido, comprobaba
el clip explícito y llamaba a `gui_gfx_putpixel`, que volvía a comprobar el
clip de superficie y los límites de almacenamiento. Por eso los controles
no aprovechaban la optimización previa de `gui_font_draw_char`.

La ruta aparece en listas, etiquetas, botones y pestañas de `gui/widget.c`.
La revisión intersecta los dos clips una vez sobre una copia local de la
superficie. Con escala 1 utiliza el dibujador de caracteres ya optimizado;
con escala mayor agrupa píxeles contiguos del glifo en rectángulos opacos
recortados. No modifica el clip del llamador ni el avance de caracteres.
Conserva el color completo, el fondo transparente, origen de superficies,
pitch, traducción mediante language_expand y la condición de fin de cadena.
Las fuentes proporcionales con negrita/cursiva conservan su implementación.

El único archivo de producción editado en esta revisión es `gui/font.c`,
sobre sus cambios anteriores. Se compilan sus copias de kernel y Vision.
No se alteran carga visual del benchmark, bloqueos, scheduler, USB ni BFS4.

## Verificación de corrección

`tests/desktop/test_clipped_text.py` conserva el algoritmo anterior como
referencia. Ejecuta 20.000 cadenas con glifos de un byte, escalas negativas,
cero y 1–8 (las no positivas se normalizan a 1), dos clips independientes,
orígenes, pitch con padding, fondo arbitrario, bordes de memoria y texto
nulo. Incluye una expansión de idioma simulada; no sustituye una prueba del
catálogo de idiomas. Comprueba píxeles y que el clip del llamador no cambie.

Se ejecuta en 32 bits con instrucciones compatibles con Pentium III, sin
SSE/SSE2 y con ASan/UBSan. Pasó. También pasó la regresión anterior de 50.000
caracteres y 50.000 líneas (`test_raster_spans.py`). Kernel y Vision compilaron.

Para la cadena de control "Benchmark", escala 1, las llamadas a putpixel
bajan de 116 a cero. El resultado final de píxeles se conserva. No se elimina
el dibujo de los píxeles; se elimina trabajo repetido de comprobación.

## Medición aislada del algoritmo

El test vuelve a compilar sin sanitizadores ni el contador de llamadas
para medir tiempo de CPU del proceso anfitrión con `clock()`. Tres repeticiones
por escala; 20.000 dibujos por repetición y misma carga para ambas funciones.
No son mediciones de la Dell ni FPS de un escritorio. El compilador puede
optimizar funciones dentro del ejecutable de prueba de forma distinta al SO.

| Escala | Mediana anterior, us por lote | Mediana nueva, us por lote |
|---|---:|---:|
| 1 | 119320 | 37361 |
| 2 | 319806 | 146893 |
| 3 | 412653 | 116675 |

Se conservan las nueve parejas originales en
`build/dell-text-fix/test-clipped-text.log`. Estos datos apoyan una reducción
del costo de esta rutina, no una multiplicación equivalente de los FPS.
La pintura directa del monitor también utiliza otras rutas de texto.

## Artefacto

Imagen: `build/dell-text-fix/bleskernos-usb-dell-text-fix.img`.
Tamaño: 806354944 bytes (769 MiB).
SHA-256: `bcd90730e998085fcfe0eb369dadcc9140e3167b3749a4aa7fa7b45b7f8e88cf`.
`image-verification.json` verifica kernel y payloads; `SHA256SUMS` registra
la imagen distribuible. La imagen pipeline anterior se conserva.

Las esperas por dominios compartidos siguen pendientes de cuantificar. Esta
optimización no afirma resolverlas ni alcanzar 30 FPS. Los resultados físicos
de esta imagen deben compararse con las tres ejecuciones solicitadas de
pipeline, usando resolución, ventanas y dispositivo iguales.

## Integración USB

La imagen final pasó el arranque USB UHCI, 20 casos con 31 muestras por caso,
guardado y verificación persistente del TXT de 15158 bytes. Se inspeccionó
la captura del monitor: etiquetas, botones, pestañas y resultados legibles.
Evidencia: `test-usb/result.json`, `PERFRESULT.TXT`, `boot.log` y `results.png`.

La corrida funcional QEMU/TCG informó 7 FPS, 24 pinturas completadas en
3040 ms, pintura media 88 ms, máximo 250 ms y máximo entre callbacks 260 ms.
Composición media 12192 us; presentación media 10244 us. No se ejecutó en
esta revisión una comparación A/B completa repetida de escritorio; no se
atribuye la diferencia con corridas antiguas exclusivamente a esta función.
No es una predicción de los FPS físicos de la Dell.

## Corrección del verificador de ventanas

La primera prueba pasó los controles visuales, pero al cerrar QEMU quedó
una transacción de un servicio en el diario. El extractor rechazó correctamente
el disco sin recuperar. El runner había escrito `passed: true` demasiado pronto,
antes de extraer/comprobar el archivo persistido.

Se corrigió `tests/desktop/run_dell_performance_smoke.py`: borra resultados
obsoletos al iniciar, espera la salida de QEMU, recupera el diario únicamente
en el disco privado detenido y publica éxito después de verificar bytes y BFS4.
Se conservan el fallo original y su recuperación en `test-windows-first/`.
La recuperación del primer disco comprobó los 196745 bytes esperados.
No se alteró la política de persistencia ni el código BFS4/USB.

La repetición final con el runner corregido pasó: Pentium III, ventanas antigua
y compacta, movimiento, colores, ratón y persistencia de 196745 bytes. El
`result.json` incluye `persistence_verified: true`. El resumen consolidado es
`build/dell-text-fix/test-summary.json`.
