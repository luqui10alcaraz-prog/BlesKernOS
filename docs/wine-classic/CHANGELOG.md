# Cambios de la serie

## 2026-11-28

- El supervisor del escritorio ejecuta periódicamente el recolector acotado
  de tareas terminadas. Antes, los auxiliares de Wine podían dejar marcos
  ocupados en reposo hasta que otra acción del usuario creara tareas.
- El perfilador QMP toma una instantánea temporal del invitado, contrasta
  el contador del pool con el bitmap y vincula marcos, mapas y tareas zombis.

- El inventario ahora lee las importaciones Win32 de los módulos ELF de Wine.
  Se construyeron perfiles diferenciados y complementos restaurables para
  D3DX9, D3DX10/11 y D3D12, con selección de imagen desde Make.
- Se añadió la medición de cierre normal, muestras de RAM retenida y
  reapertura de Notepad en el mismo invitado. La primera medición completa
  de cierre se archivó junto con los fallos observados.
- Se construyeron medios ATA y USB v1, y se verificó teclado y portapapeles
  en Notepad en ambos perfiles reducidos. DirectDraw mostró el mismo fallo
  de TCG/VGA estándar en Full, Classic y Core.

- Goal principal activo y doce fases persistentes, solicitud preservada.
- Inventario reproducible por archivo/hash y lectura de imports normales y
  diferidos PE y DT_NEEDED ELF32, sin dependencia de readelf en el host.
- Runner TCG snapshot con identidad de imagen antes/después, logs y resultados
  persistentes; fixture y staging en copia nueva para observar Notepad/memoria.
- Manifiestos de componentes y perfiles candidatos, resolución de dependencias,
  empaquetado en destino nuevo, verificación de hashes, add-ons y Full intacto.
- Solo SDK/manuales se hacen opcionales. Ninguna poda de DLL, cambio de RAM,
  aceleración, ABI ni optimización del kernel se atribuye a esta serie.
- Regresiones del empaquetador y mantenimiento del test de política Wine.
- Inventario de instalación BFS4 sin montar y generación de imagen candidata
  en copia nueva, con comprobación de datos retirados y filesystem limpio.
- Runner funcional con TCG opcional, comando/CPU registrado y opción para
  omitir las costosas trazas de interrupciones QEMU; KVM sigue predeterminado.

Pruebas, cifras y estado exacto: BASELINE.md, BENCHMARKS.md y PROGRESS.md.
