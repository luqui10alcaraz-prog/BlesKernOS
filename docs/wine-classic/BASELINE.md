# Línea base reproducible, parcial

## Recolección de procesos después del cierre

QEMU TCG, Pentium III, 256 MiB, Full y un ciclo funcional de Notepad por
variante. Se compiló el mismo árbol antes y después de activar la recolección
periódica en el supervisor. Los dos cierres terminaron con salida 0 y
pasaron teclado y portapapeles.

| Muestra | Control | Recolección periódica |
|---|---:|---:|
| RAM física antes de lanzar | 26,83 MiB | 26,83 MiB |
| RAM física con Notepad abierto | 133,49 MiB | 133,47 MiB |
| RAM física tras la última espera | 75,03 MiB | 27,04 MiB |
| Marcos del pool tras la última espera | 10.773 | 33 |
| Espacios de proceso / tareas zombis sin liberar en esa muestra | 5 / 15 | 0 / 0 |

La diferencia tardía fue 47,99 MiB de RAM física global, de los que
41,95 MiB corresponden al pool de marcos. La primera superficie fue
30,480 s en control y 35,150 s con el cambio. Una ejecución por variante
no establece el impacto sobre el tiempo de carga y este ensayo se hizo
con capturas QMP pausadas.
[Comparación](evidence/idle-reaper-comparison.json).

## Metadatos de caché con Notepad abierto

Un segundo A/B mantuvo la recolección periódica en ambos kernels y cambió
solo la asignación de descriptores pequeños de archivo del paginador.
En Full, TCG Pentium III, 256 MiB, teclado, portapapeles y cierre pasaron.
La RAM física muestreada con Notepad abierto pasó de 133,47 a 132,39 MiB.
Los marcos de metadatos pasaron de 2.481 a 2.211 (1,05 MiB recuperados).
El candidato alojó 96 fuentes y 194 bloques en 20 marcos de supervisor y,
después del cierre, quedaron cero marcos de metadatos y 33 marcos en el
pool total, como en el control. La primera superficie fue 35,150 s en el
control y 35,860 s en el candidato. Se trata de una muestra por variante
con el invitado pausado durante las capturas, insuficiente para inferir un
cambio de latencia. [Comparación del agrupador](evidence/pager-slab-comparison.json).

## Distribución de memoria en Core con 192 MiB

TCG Pentium III, un vCPU, muestra de reposo antes de cargar Wine. El rango
ELF de 128 a 160 MiB queda reservado en todas las configuraciones.

| Configuración | Pool libre | Heap libre |
|---|---:|---:|
| Kernel v2, fixture GUI, sin swap | 30.748 KiB | 69.308 KiB |
| Kernel v2, fixture GUI, swap ATA de 96 MiB | 30.340 KiB | 68.953 KiB |
| Pool a ambos lados de la ventana, heap de 48 MiB, fixture GUI, sin swap | 79.692 KiB | 19.833 KiB |
| Pool a ambos lados de la ventana, heap de 48 MiB, arranque nativo | 81.664 KiB | 23.189 KiB |
| Pool a ambos lados de la ventana, heap de 56 MiB, fixture GUI, sin swap | 71.380 KiB | 27.993 KiB |
| Pool a ambos lados de la ventana, heap de 56 MiB, fixture GUI, swap ATA de 96 MiB | 71.308 KiB | 27.817 KiB |

El kernel v2 agotó marcos durante `fork` con y sin swap. La muestra del
fixture con swap verificó que estaba habilitado antes de iniciar Wine.
Con 48 MiB de heap, Notepad llegó a primera superficie a 55,040 s. El
fixture abortó al detectar errores de asignación de la caché VFS durante
la entrada de texto. La coincidencia parcial con otro ensayo impide usar
ese tiempo como comparación de rendimiento.
Con 56 MiB de heap hubo margen adicional en el heap al reposo, pero `fork`
agotó el pool durante el arranque de Wine. El plazo de 150 s terminó sin
primera superficie. [Resultado](evidence/core-compact-pool-192-heap56/failure.json).
También agotó marcos durante `fork` con swap ATA habilitado y no llegó a
primera superficie en 180 s. En ese ensayo, el contador se tomó antes de
lanzar Wine. [Log con swap](evidence/core-compact-pool-192-heap56-swap/boot.log).
[Control sin swap](evidence/core-pager-slab-192/summary.json)
[Control con swap](evidence/core-media-v2-192-swap/boot.log)
[Arranque nativo](evidence/core-compact-pool-native-192/result.json)
[Ciclo incompleto](evidence/core-compact-pool-192-heap48).

La repetición sin swap con 48 MiB de heap completó teclado, portapapeles,
descarte y salida 0. Primera superficie a 48,120 s. La RAM global muestreada
fue de 26,81 MiB antes de abrir, 122,72 MiB con Notepad abierto y 26,86 MiB
en la última muestra tras cerrar. El resultado registra dos intentos
fallidos de asignar 1.920.000 bytes en el staging de pintura de ventanas.
[Resultado con presión en el heap](evidence/core-compact-pool-192-heap48-observe/result.json).

## Dos ciclos de Core a 200 MiB

Con el kernel del diagnóstico a 192 MiB, Core completó dos ciclos de
Notepad a 200 MiB, sin swap y sin fallos de asignación registrados. Pasaron
teclado, portapapeles, descarte, reapertura y ambas salidas con código 0.
La primera superficie se registró a 40,840 y 41,480 s de reloj del launcher.
La RAM física global partió de 26,81 MiB. Las muestras activas fueron de
129,48 y 129,47 MiB, y las tardías tras cerrar de 27,00 y 27,01 MiB.
Ambas muestras de cierre quedaron 0,19 MiB sobre la inicial.
[Resultado](evidence/core-compact-pool-200-vfs-bypass/result.json).

## Ciclo funcional de Core a 248 MiB

Core v2, TCG Pentium III y un vCPU. El fixture verificó teclado,
portapapeles, diálogo de descarte y cierre con código 0. Primera superficie
a 35,420 s de reloj del launcher. La RAM física global muestreada fue de
26,81 MiB antes del lanzamiento, 129,94 MiB con la aplicación abierta y
27,00 MiB en la última muestra tras cerrar. El sobrante fue de 0,18 MiB.
Esta ejecución cubre un solo ciclo y el documento se descartó.
[Resultado](evidence/core-media-v2-248-focus/result.json).

## Cierre normal de Notepad con kernel de diagnóstico congelado

El fixture funcional comprobó teclado y portapapeles, cerró el documento
sin guardar a través de la interfaz y observó salida 0 y fin del launcher.
Se ejecutó en QEMU TCG Pentium III, 256 MiB, un vCPU, con el kernel registrado
en `evidence/lifecycle-original-256-cycle1/artifacts.json`. El kernel de esta
prueba y el de la prueba de arranque de la imagen original son distintos.

| Punto del primer ciclo | RAM física global muestreada | Procesos / hilos |
|---|---:|---:|
| Antes de abrir | 26,83 MiB | 8 / 10 |
| Notepad abierto y con entrada verificada | 133,55 MiB | 19 / 52 |
| Tras cierre y 5 s de espera, más observación | 76,50 MiB | 8 / 10 |
| Segunda muestra tras cierre | 75,81 MiB | 8 / 10 |

Primera superficie a los 29,880 s de reloj del launcher. Desde el envío
del cierre hasta observar el fin del launcher pasaron 6,748 s de host,
incluida la interacción con el diálogo y la observación QMP. La última muestra
tras cerrar conservaba 48,98 MiB sobre la base, con 54 entradas de caché VFS
y 11.333.632 bytes reportados por ese contador. El total retenido incluye
otras asignaciones que este ensayo no atribuye por propietario. Se inició
la segunda apertura, pero la interrupción dejó su medición incompleta. Una
segunda VM de referencia obtuvo salida 1 antes de la primera superficie.

Una repetición posterior completó ambos ciclos en el mismo invitado. La
primera superficie tardó 30,710 s y la segunda 36,190 s. Los dos cierres
terminaron con código 0 y el launcher finalizó en 6,871 s y 6,771 s de host.
Las muestras físicas al abrir fueron 133,51 y 133,86 MiB. Después de la
segunda espera tras cada cierre quedaron 74,89 y 75,33 MiB, respectivamente,
frente a 26,83 MiB en la base. Los recuentos volvieron a 8 procesos y 10
hilos en ambos cierres. Antes de reabrir se muestrearon 69,41 MiB.
La pareja usa el reloj del launcher para la primera superficie y no basta
para establecer la distribución de tiempos. La entrada y el portapapeles
se verificaron en ambos ciclos. [Resultado y muestras](evidence/lifecycle-original-256-final/result.json).

Fecha: 2026-11-28. No autoriza todavía cambios estructurales del runtime.
Se preservan Wine Full, el disco fuente y los cambios previos del workspace.

## Archivos

`evidence/package-original.json`: rootfs del paquete local Wine 11.0,
439687586 bytes lógicos (419,32 MiB), 4707 archivos, 0 enlaces simbólicos
observados en esta copia. No es tamaño de RAM ni bloques asignados en disco.
El inventario guarda cada hash, formato e importaciones/dependencias analizadas.
62360454 bytes corresponden a `opt/wine/include`. Las coincidencias por hash
suman 37228228 bytes lógicos redundantes; no se deduplicaron prefijos ni DLL.

Los planes Core/Classic contienen 352665709 bytes (336,33 MiB), conservando
todo el runtime y haciendo opcionales SDK y manuales. El ahorro lógico es
87021877 bytes, 19,791752 %. Licencias y metadatos de build quedan fuera
del rootfs y se preservan. Esto no mide ahorro de RAM, instalación BFS4 o CPU.

## Imagen original

Inventario de la instalación real en BFS4:
`evidence/installed-original.json` y `installed-classic.json`.
Alcance: `/OPT/WINE`, `/WINEGATE`, `/SYSTEM/WINE`, WINE.BEX y WINE.CPL.
La instalación original suma **440140045 bytes lógicos** y **451121152 bytes
en extents de datos**; el candidato, **353118168** y **360448000** respectivamente.
No incluye metadatos comunes del filesystem. El disco raw conserva 805306368
bytes de capacidad: no se presenta ese archivo como una imagen más pequeña.
Los hashes de todos los archivos retenidos coinciden. BFS4 limpio en ambos;
libres: 34489 → 56626 bloques (22137 adicionales). No se cambiaron archivos
de aplicaciones Windows, registro, runtime, compositor ni kernel en el candidato.
El hash de la imagen candidata y las rutas retiradas constan en
`evidence/image-classic-artifacts.json`.

`build/bleskernos-ata-user.img`, SHA-256
`deab324699b7ca1235d4ad578c0f0e7f59f36152de0ac0736ec386acf2634f40`.
QEMU Windows 10.2.0-rc4-12104-gb2a6201393, TCG single-thread,
CPU pentium3, 1 vCPU, VGA std, IDE, sin NIC. Los comandos completos constan
en cada `evidence/tcg-pentium3-*/result.json`. El hash antes/después coincide.

| RAM QEMU | used_kib al IDLE (contador global guest) | Escritorio liberado, tiempo host observado | Wine |
|---|---:|---:|---|
| 16 MiB | 10452 | 3,047 s | Diferido; no se ejecutó aplicación |
| 24 MiB | 13627 | 3,047 s | Diferido; no se ejecutó aplicación |
| 32 MiB | 15033 | 3,047 s | Diferido; no se ejecutó aplicación |
| 48 MiB | 15034 | 3,032 s | Diferido; no se ejecutó aplicación |
| 64 MiB | 15805 | 3,047 s | Diferido; no se ejecutó aplicación |
| 128 MiB | 19852 | 3,047 s | Diferido; no se ejecutó aplicación |
| 256 MiB | 26090 | 3,047 s | Diferido; no se ejecutó aplicación |

Tiempo host muestreado cada 250 ms; incluye emulación/almacenamiento del host.
No extrapolar a Pentium III físico ni a latencia de aplicación. `used_kib`
es el contador administrado del kernel; conservar también managed/unmanaged
y heap en los resultados, sin sumarlos como cantidades independientes.

## Notepad original, diagnóstico TCG 256 MiB

`evidence/notepad-original-256-v2/{boot.log,result.json,summary.json}`.
Imagen desechable en `build/wine-classic/baseline-v2/test.img`; kernel/runtime
de origen y launcher recompilado solo para habilitar diagnóstico por defecto.
`artifacts.json` guarda identidad del disco, probe, fixture y launcher.
Muestreo antes de lanzar y cada cinco segundos guest durante un minuto.

- Primera superficie declarada por el launcher: **31790 ms**, título
  `notepad.exe`. No se comprobó aún edición/guardado ni primera respuesta.
- Base física global heap+frames: **27090944 bytes**.
- Máximo entre muestras: **139120640 bytes**, incremento **112029696 bytes**.
  No es pico absoluto ni memoria privada de Notepad.
- Última muestra: **138813440 bytes**, incremento **111722496 bytes**.
- Snapshot base: 9 procesos / 11 entradas de hilo; último: 20 / 53.
  Incluye monitor y sistema. La capacidad es 128; no se alcanzó ese límite.
- No hay fallo de aplicación observado; fixture terminó. El cierre de QEMU
  no constituye medición de liberación de Wine.

La primera prueba `notepad-original-256` tuvo un error del fixture al pasar
opciones y ruta en un solo argv. Se preserva como fallo de metodología y
no se usa para comparar consumo de un Notepad abierto.

`summary.json` separa muestras globales y por proceso. La física se calcula
como `(heap_pages+vm_pages)*4096`; `system_bytes` es otro contador global y
no se agrega. RSS puede repetir páginas compartidas entre procesos.
Virtual/committed cubren mmap/brk, sin cobertura completa del ELF. Todavía
no existe una separación física privada/compartida exacta en este informe.

## Campos todavía sin medir

Prueba funcional adicional del runtime original: PASS en
`evidence/notepad-functional-tcg/result.json`: teclado y portapapeles antes y
después de reiniciar Vision, conservando ventana y compositor Ring 3.
Usa la batería existente, que instala sus fixtures, recompila el launcher de
diagnóstico y actualiza Vision/PS2MOUSE en su copia. No es la misma imagen
instrumentada para las muestras de RAM, ni se usan sus tiempos como benchmark.
El intento KVM anterior falló por permisos de `/dev/kvm` antes de ejecutar el
guest; `notepad-functional/qemu.log` conserva ese fallo de infraestructura.
La misma batería pasó en el candidato reducido, con 256 MiB TCG y VGA std:
`evidence/notepad-classic-functional-tcg/result.json`. Cubre entrada,
portapapeles y supervivencia al reinicio del compositor, no sesiones largas,
guardado, aplicaciones comerciales ni los restantes subsistemas.

Arranque frío/caliente repetido, primera respuesta funcional, pico absoluto,
DLL activas, CPU comparable, operaciones/bytes de disco por fase, rendimiento
gráfico, cierre y memoria liberada, estabilidad y aplicaciones comerciales.
No completar estos campos con cero ni copiar valores históricos incompatibles.
La especialización del runtime Core/Classic permanece pendiente de esos gates.
