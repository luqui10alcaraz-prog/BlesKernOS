# Dell C600: trabajo redundante en el compositor

El segundo resultado fisico enviado por el usuario muestra 8 FPS frente a
9 FPS anteriores, presentacion completa cercana a 24 ms en ambos y cambios
mixtos en CPU/RAM. Esos datos no demuestran una mejora grafica. Tampoco
permiten atribuir cada pausa a una funcion sin los TXT de las muestras.

## Lectura correcta de los indicadores

- La columna `med` es mediana; no es el promedio aritmetico.
- `repintado: 190 ms max` mostraba `probe_max_gap_ms`: el mayor intervalo
  entre inicios de callbacks. Incluye espera del cliente, dibujo anterior,
  composicion, presentacion y planificacion. No mide una copia de 190 ms.
  La etiqueta ahora dice `entre pinturas`.
- La duracion junto a `Benchmark v2` corresponde a las cargas detalladas;
  no incluye necesariamente toda la secuencia anterior v1 y posterior GUI.
- El TXT agrega pinturas cliente completadas y su tiempo de pared promedio
  y maximo. La medicion incluye la consulta de geometria, layout, dibujo,
  syscalls y preempcion; tiene resolucion PIT. Excluye callbacks que no
  terminan dentro del intervalo. No se presenta como tiempo puro de CPU.

## Trabajo eliminado

El bevel exterior rellenaba toda la ventana. Despues se rellenaba de nuevo
el cuerpo, y finalmente el cache opaco del cliente reemplazaba esos pixeles.
Ahora el bevel rellena solo fuera del cuerpo, y el cuerpo se inicializa solo
fuera de los pixeles opacos que esa composicion copiara. Ventanas sin cache,
caches pequenas tras un resize y callbacks sincronicos conservan el fondo.
Los menus conservan la franja que queda fuera del contenido del cliente.

Ademas, al componer el cache del escritorio se omite la parte cubierta por
la ventana visible con mayor interseccion en el clip. Se usan hasta cuatro
rectangulos disjuntos, sin asignaciones ni listas crecientes. Las ventanas
software son opacas y se pintan a continuacion. Los menus del shell siguen
su composicion superior, y las capturas GPU conservan el fondo completo.
No se modifican el transporte USB ni las estructuras publicas de ventanas.

No se reemplaza la prueba animada por una animacion mas barata: el monitor
sigue pintando el mismo contenido y solicitando invalidaciones cada 20 ms.
El cambio reduce trabajo del compositor real.

## Verificacion

`tests/desktop/test_window_overdraw.py` compara el pintor real con una copia
congelada del anterior, tras componer el contenido, en 3000 escenarios.
Cubre clips, posiciones fuera de pantalla, ventanas sin decoracion, menus,
cache ausente/incompleto/RGB332, streaming, iconos, foco y setup. Usa
ASan/UBSan. Para una ventana de 120x88, las escrituras del marco y del fondo
antes de copiar el cliente bajan de 22331 a 9351, con salida identica.

`tests/desktop/test_damage_cache.py` comprueba comparacion pixel por pixel
con y sin oclusion, ventanas movidas/ocultas/minimizadas, clips, cache RGB332,
restauracion del clip, overlays y fallback GPU. En su caso 64x48 con ventana
40x32 se evitan 5120 bytes de copia del fondo por composicion.

Las pruebas existentes de callbacks, propiedad de buffers, invalidacion y
limpieza de upcalls comprueban los caminos asincronicos que se mantienen.
Las pruebas de QEMU verifican colores, movimiento y persistencia en ventanas
antiguas y compactas, y el benchmark real desde USB con TXT persistente.
Sus tiempos no predicen el rendimiento de la Dell.

## Prueba fisica siguiente

Usar la imagen `build/dell-gui-overdraw-fix/bleskernos-usb-dell-gui-overdraw-fix.img`.
Ejecutar tres veces la prueba con las mismas ventanas abiertas y guardar
cada TXT con un nombre distinto. Comparar FPS, tiempo cliente, composicion,
presentacion y pausas entre callbacks por ejecucion, conservando los originales.
Las pruebas de pixeles demuestran menor trabajo; no demuestran aun mayor FPS
fisico ni alcanzar 30 FPS.

## Artefactos finales

`build/dell-gui-overdraw-fix/test-summary.json` resume las verificaciones.
`test-usb/result.json` comprueba 20 casos y el TXT persistente de 15071 bytes;
`test-windows/result.json` comprueba ambos tipos de ventana y 196745 bytes
persistentes. `image-verification.json` y `SHA256SUMS` identifican la imagen
final de 769 MiB y sus payloads, con el inicio normal del sistema.

La corrida USB emulada registro 20 pinturas cliente completadas, promedio
129 ms y maximo 320 ms, composicion promedio 22191 us y 6 FPS. Son tiempos
de pared bajo TCG con otras tareas activas. Se guardan para verificar la
instrumentacion; no son una prediccion ni una comparacion controlada del
rendimiento fisico. El TXT original conserva las muestras.
