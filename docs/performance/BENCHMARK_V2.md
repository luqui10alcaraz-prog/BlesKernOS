# Benchmark detallado v2

Abrir **Diagnostico de rendimiento**, elegir **Prueba completa** y dejar terminar.
Durante la prueba la pantalla cambia de color brevemente y el sistema puede
responder mas lento. Cerrar otras aplicaciones para comparar resultados. El
benchmark funciona con un solo CPU; en SMP conserva la restriccion existente.

En la pestana de resultados, hacer clic dentro del panel para pasar de pagina.
Cambiar la ruta junto a **TXT** si hace falta y pulsar **Guardar TXT**.
La ruta inicial es `/PERFRESULT.TXT`. El guardado comprueba escritura y
sincronizacion del volumen; no anuncia exito si el informe se trunca o falla
el sync. El TXT conserva las mediciones del benchmark aunque luego siga el
muestreo normal del monitor.

## Que cambia

La puntuacion historica v1 usaba umbrales fijos y presentaciones de 160x120.
Una nota de 98/100 podia coexistir con pausas grandes al mover ventanas.
La interfaz v2 prioriza tiempos y cuadros reales, sin inferir fluidez de esa
nota. La API antigua y su estructura mantienen el mismo tamano.

La nueva API es `bk_perf_benchmark_detailed(resultado, sizeof(*resultado))`,
version 2, disponible desde API del sistema 41. Rechaza buffers de tamano
incompatible sin escribirlos. Las estructuras estan en
`sdk/include/bleskernos_benchmark.h`.

Cada carga registra 31 muestras, mediana, promedio, minimo, p95, p99, maximo,
errores, bytes utiles, operaciones por lote y muestras originales. Se usa
percentil por rango cercano: con 31 muestras p99 equivale al maximo; no sirve
para estimar pausas extremadamente raras. La tasa KiB/s usa el tiempo total,
no un promedio de tasas. Los lotes adaptativos buscan al menos 20ms para
CPU/RAM/dibujo/yield/directorio, hasta 4096 operaciones, excluyendo calibracion
y dos calentamientos. Sus percentiles son tiempos por operacion del lote,
no distribuciones de latencias individuales. Las lecturas y presentaciones
no se agrupan.

Pruebas (20 casos con un disco, hasta 24 con tres):

- Mezcla entera: cadena de 65536 iteraciones dependientes.
- Copia, relleno y acceso dependiente a memoria, cada uno con conjuntos de
  16KiB, 256KiB y 2MiB. La cadena recorre una permutacion con 65536 accesos por
  operacion; sus tiempos corresponden al recorrido, no a un acceso individual.
- Dibujo en RAM del tamano del escritorio: gradiente y 32 lineas.
- Relleno y presentacion de 160x120, 640x360, pantalla completa y cuatro
  regiones separadas, con flush y espera de fence; se restaura la pantalla.
- Yield (puede no cambiar de tarea) y retraso al despertar tras un tick.
- Listado caliente de `/SYSTEM/PROGRAMS`, hasta 64 entradas.
- Lectura secuencial de 64KiB y aleatoria de 4KiB, comenzando por el dispositivo
  raiz y hasta otros dos medios. Se muestra el nombre exacto. Las lecturas
  aleatorias usan una semilla fija; caches no se vacian.
- Prueba de GUI de tres a diez segundos: el monitor solicita repintados cada
  20ms entre solicitudes y mueve una marca. Extiende la observacion hasta
  reunir ocho intervalos de pintura o llegar a diez segundos; una llamada IPC
  puede superar ese limite y se informa el tiempo real. Registra FPS y tiempos reales del compositor,
  composicion y presentacion, ademas de intervalos entre callbacks de pintura y la mayor espera al pedir
  un repintado (incluye IPC). Sin dos callbacks no inventa una pausa de cero.

Separa pruebas omitidas, errores y mediciones de resolucion insuficiente.
Conserva modo grafico, driver, capacidades, RAM libre, reloj, PIT, TSC
calibrado, objetivo de FPS y dispositivo raiz al iniciar el benchmark.

## Interpretacion y limites

Las presentaciones cuentan cuadros que superan 16.667ms y 33.333ms. El techo
FPS calculado con p95 corresponde solamente a esa carga aislada. No incluye
componer las ventanas ni la latencia de entrada; la prueba animada agrega
observacion del compositor real. Los FPS del compositor no son la frecuencia
fisica del monitor. El monitor mismo contribuye carga durante la animacion.
Los intervalos de callbacks y las esperas de IPC tienen resolucion del PIT y se conservan hasta128.

Se prefiere ACPI PM de frecuencia fija. Si no esta disponible se usa TSC
calibrado y contrastado con PIT; si discrepa, el caso queda marcado como
resolucion insuficiente por respaldo PIT. Nunca se fabrica una duracion de
1us para una medida de cero ticks. La resolucion nominal de 1us no promete
exactitud de 1us ni elimina interrupciones, caches o cambios de energia.

Los accesos de bloques son solo lectura. No se miden escrituras de datos,
latencia de sync, arranque frio, aceleracion 3D, rendimiento x87, corrupcion
silenciosa de memoria/disco ni latencia fisica raton-pantalla. Las colas raras
requieren una sesion mas larga y observacion en el equipo real. Las cifras de
QEMU validan que las pruebas funcionan, no predicen el rendimiento de la Dell.

Se tomo como referencia metodologica la separacion entre cache y memoria
mediante distintos conjuntos de trabajo, explicada por
[STREAM](https://www.cs.virginia.edu/stream/ref.html). El codigo es propio y
estos resultados **no son un resultado estandar STREAM**.

## Compilar y verificar

```sh
make -j2 build/stage2.bin lbs-apps
python3 tests/performance/test_benchmark_stats.py
python3 tests/performance/test_benchmark_clock.py
python3 tools/prepare_benchmark_image.py
python3 tests/performance/run_benchmark_monitor.py
python3 tests/performance/run_benchmark_monitor.py --usb --out build/benchmark-v2/test-usb --timeout 600
```

La imagen conserva las correcciones de boot/cache USB que ya arrancaron en
la Dell. Se reconstruyen todos los clientes LBS porque SYSTEM.LBS agrega una
importacion del host; mezclar la biblioteca nueva con bridges antiguos puede
impedir cargar aplicaciones. El preparador verifica todos los payloads que
actualiza y no modifica la imagen fuente ni dispositivos fisicos.

## Validacion de esta entrega (2026-10-23)

Pasaron las pruebas de estadisticas y reloj, y la auditoria de 140 clientes
LBS. El monitor real, enlazado a las bibliotecas nuevas, completo 20 casos
sin errores tanto en ATA como arrancando desde PIIX4 UHCI con 4030464 sectores
de 512 bytes (la capacidad indicada por el USB de la Dell). Se comprobo la
proteccion ante buffers API de tamano incorrecto y que otra tarea sigue
avanzando durante la prueba.

El guardado produjo informes completos y persistentes de 14581 bytes en ATA
y 14805 bytes en USB, verificados despues de detener QEMU y comprobar BFS4.
Los cuatro casos de presentacion completaron sus 31 muestras. El informe
conserva la misma muestra de GUI en las dos secciones que la muestran y
registra correctamente la profundidad de color efectiva.

Artefactos locales: `build/benchmark-v2/test-summary.json`,
`build/benchmark-v2/image-verification.json`, los `PERFRESULT.TXT` en
`test-ata/` y `test-usb-final/`, y la imagen `bleskernos-usb-benchmark-v2.img`.
La imagen de entrega mantiene el inicio normal; las autopruebas solo se
instalan en copias privadas. Incluye los headers SDK de la nueva API.
