# Límites y riesgos abiertos

- Core PIC a 128 MiB pasó con un kernel de diagnóstico que ajusta
  la puerta de Wine, el reparto de marcos y el tope de tareas. Los
  medios distribuidos en esta etapa conservan la política habitual.
  A 96 MiB, la geometría de heap y pool y los 79,19 MiB medidos en el
  diagnóstico dan prioridad a reducir más el conjunto de trabajo
  antes de intentar una habilitación general. La prueba nativa con
  swap a 32 MiB valida el paginador en ese invitado.
- El repositorio y los prefijos examinados aportaron WineMine para
  probar un juego Win32. Word 97 y juegos comerciales siguen
  pendientes de un medio Win32 autorizado. El ISO local de Quake II
  contiene el port nativo BEX.

- Classic v1 completó Notepad y su cierre una vez, pero la reapertura de la
  misma sesión terminó con código 53. Falló la carga de siete DLL ELF
  presentes con hashes idénticos a Full, entre ellas GDI32 y USER32.
  Full había aprobado dos ciclos y también tuvo un fallo aislado de primer
  arranque. Aún falta aislar qué estado del invitado provoca el fallo.
  [Evidencia Classic](evidence/lifecycle-classic-runtime-v1/failure-summary.json).

- DirectDraw en VGA std con el renderer predeterminado falló en
  `DirectDrawCreateEx` en Full y Core PIC. En Core PIC, el guard FBO
  permitió llegar al adaptador 2D automático tras detectarse la
  ausencia de `ARB_fragment_shader`. El readback pasó y el ejecutable
  salió con código 0. La repetición falló antes, en la creación de
  ventana. La ruta GDI por ejecutable pasó en Full, Classic y Core PIC.
  Classic r2 pasó un render de función fija en OpenGL 1.2. En Core r2,
  la prueba D3D9 careció de adaptador.
  [Fallo predeterminado](evidence/classic-directdraw-r2/full/boot.log)
  [Fallo de ventana de Classic](evidence/classic-directdraw-r2/classic-gdi/boot.log)
  [Classic con GDI](evidence/classic-directdraw-r2/classic-gdi-retry/result.json).

- En un ATA instalado desde el CD Classic PIC, Notepad registró
  `nodrv_CreateWindow` y pasó al repetir con trazas activadas. El texto
  sobre Explorer es el diagnóstico que inicializa `win32u` antes de
  esperar el registro del controlador gráfico. La causa del arranque
  intermitente requiere capturar el fallo en esa ruta.
  [Fallo](evidence/resume-2026-11-29/256-classic-pic-cd-installed-r1/failure.json)
  [Repetición](evidence/resume-2026-11-29/256-classic-pic-cd-installed-trace/result.json).

- En arranques desde discos instalados por los CDs r2, el launcher
  registró `rootless start` y agotó el plazo antes de `x-ready`.
  En Core a 160 MiB, la pila capturada mostró a XFBDEV en
  `sys_read_resident → kernel_domains_enter → kmutex_lock`.
  Vision retenía el dominio VFS durante un cuadro al tomar la captura.
  El caso ocurre antes de cargar el controlador gráfico Win32.
  [Core a 160 MiB](evidence/resume-2026-11-29/160-core-pic-cd-installed-r2/failure.json)
  [Pila simbolizada](evidence/resume-2026-11-29/160-core-pic-cd-installed-r2/stack-symbols.json).

  Al desactivar la traza de interrupciones de QEMU, el control y el
  kernel con una pausa de un tick tras liberar VFS avanzaron hasta
  `x-ready`. Ambos fallaron después en `nodrv_CreateWindow`. La pausa
  quedó como prueba de diagnóstico. Otro ensayo en el ATA Core
  instalado, con el `win32u.so` instrumentado, registró el controlador
  cargado y completó el ciclo. La causa de la intermitencia Win32
  sigue abierta.
  [Control](evidence/resume-2026-11-29/160-core-pic-cd-vfs-control-r2/serial-observations.log)
  [Pausa de cuadro](evidence/resume-2026-11-29/160-core-pic-cd-vfs-handoff-r2/serial-observations.log)
  [Repetición instrumentada](evidence/resume-2026-11-29/160-core-pic-cd-driver-r2/result.json).

  Restaurar los permisos BFS4 en una copia del ATA Core permitió
  completar el primer ciclo a 160 MiB. La reapertura volvió a fallar
  en `nodrv_CreateWindow` después de una transición de ATA de DMA a
  PIO. La secuencia no identifica la causa del fallo Win32.
  [Ensayo de permisos](evidence/resume-2026-11-29/160-core-pic-cd-mode-restored/lifecycle-partial.json)
  [Traza](evidence/resume-2026-11-29/160-core-pic-cd-mode-restored/serial-observations.log).

  Desde el CD con modos, ambos perfiles mostraron una primera
  ventana en los ensayos seriales. Dos pruebas adicionales de Core
  con el monitor de ciclo alcanzaron la primera ventana a 160 MiB
  y completaron las comprobaciones de teclado y portapapeles. Las
  dos trazas llegaron a la enumeración de hilos de `open-1`, que el
  monitor solicita tras comprobar el texto pegado. El plazo global
  del monitor terminó durante esa enumeración, antes del cierre.
  Las muestras, el foco del monitor y la reapertura disponen ahora
  de plazos propios.
  [Primer ensayo](evidence/resume-2026-11-29/core-pic-cd-file-modes-ui/failure.json)
  [Traza de open-1](evidence/resume-2026-11-29/core-pic-cd-file-modes-ui/open-1-log-tail.txt)
  [Portapapeles](evidence/resume-2026-11-29/core-pic-cd-file-modes-ui/cycle-1-clipboard.png)
  [Segundo ensayo](evidence/resume-2026-11-29/core-pic-cd-file-modes-ui-native-audit/failure.json).

- Core compilado llegó al escritorio por USB UHCI. El ciclo de Notepad
  arrancó TinyX, registró `PlugPlay` 1053 y el mensaje genérico de Explorer
  de `win32u` al cargar el controlador gráfico, y salió con código 1.
  El control Full por USB registró también PlugPlay 1053 y pasó teclado,
  portapapeles y cierre. Ambos usaron 256 MiB y el mismo kernel y fixture.
  Core pasó la repetición con traza de procesos habilitada. El cambio de
  traza impide atribuir el fallo inicial al paquete o al transportador.
  [Log Core](evidence/internal-built-core-usb-gui-r1/boot.log)
  [Control Full](evidence/internal-full-usb-gui-control-r1/result.json).
  [Repetición Core](evidence/internal-built-core-usb-gui-r2/result.json).

- A 200 MiB por ATA, Core compilado pasó teclado, portapapeles y cierre
  en la primera apertura. En la segunda salió con código 1 antes de
  crear una ventana. La repetición con traza pasó dos ciclos con el
  mismo kernel y la misma imagen base. Falta repetir sin el cambio de traza.
  [Primer ensayo](evidence/internal-built-core-200-ata-r1)
  [Repetición](evidence/internal-built-core-200-ata-r2/result.json).

- Core con PIC pasó dos ciclos de Notepad, OLE y WinMM a 256 MiB. El
  primer intento de validación en orden inverso salió con código 1 antes
  de la primera ventana. Explorer y `winex11.drv` aparecieron en la traza,
  seguidos por el diagnóstico genérico de `win32u` al crear la ventana.
  La repetición con las mismas imágenes pasó. La causa sigue abierta y
  PIC permanece experimental.
  [Fallo en orden inverso](evidence/memory-audit-pic-reverse-failure-r1/boot.log)
  [Repetición](evidence/memory-audit-pic-reverse-success-r2/comparison.json).

- EventLog bajo demanda pasó API y arranque explícito sobre un prefijo
  existente. En un prefijo creado con `--eventlog-demand`, `wineboot` y
  las API locales pasaron, pero el primer `StartServiceA` devolvió error.
  La opción es experimental y permanece fuera de los defaults.
  [Prueba con C: vacía](evidence/internal-eventlog-compiled-fresh-r1/result.json).

- Falta completar la línea base funcional y repetir las mediciones de
  Core/Classic. Desde los paquetes v1, Classic incluye D3DX9 y Core lo
  deja como componente opcional. Todavía no se midió un ahorro de RAM
  atribuible a esa diferencia de módulos.
- Wine está bloqueado por política con <=128 MiB. El arranque nativo TCG
  a 64 MiB no valida Wine; 32 MiB/Word 97 siguen siendo metas experimentales.
- Core llegó a primera superficie con 192 MiB con el pool a ambos lados
  de la ventana ELF y un heap de 48 MiB. El fixture abortó al detectar que
  las reservas de caché VFS excedían el mayor bloque libre.
  [Log del ensayo](evidence/core-compact-pool-192-heap48/boot.log).
- Otra ejecución con 48 MiB de heap completó un ciclo a 192 MiB. En el
  candidato con acceso directo tras un fallo de caché, el último ensayo
  mostró una ventana negra y se agotó el plazo de repintado sin nuevos
  fallos de asignación en el log. Falta determinar dónde se pierde el dibujo.
  [Captura del último ensayo](evidence/core-compact-pool-192-vfs-bypass/cycle-1-typed.png).
- `docs/WINE_STARTUP.md` describe la antigua precarga; el código actual ya
  difiere Wine. Se debe contrastar documentación y código antes de medir.
- La prueba antigua `test_wine_boot.py` buscaba una función retirada. Ahora
  delega al test de política actual cuando la barrera no existe; conserva
  la batería histórica para árboles que todavía la implementen.
- Primera ejecución del fixture de este proyecto pasó opciones y programa
  como un único argv del ABI nativo. Wine rechazó el directorio de aplicación.
  Es fallo del fixture; se conserva `notepad-original-256` y se corrige en v2
  pasando solo la ruta y habilitando diagnóstico en una copia del launcher.
- Las observaciones se muestrean; no constituyen pico absoluto de memoria.
  Virtual/committed del monitor no cubren todas las reservas ELF. Writable/COW
  no equivalen por sí solos a memoria privada/compartida exacta.
- El inventario es del paquete `ports/wine/package/wine-11.0-i386/rootfs`,
  no de todos los archivos Wine instalados en el disco BFS4. No confundir ambos.
- La instrumentación y TCG alteran tiempos; falta frío/caliente, cierre,
  recursos retenidos, presión de memoria, sesiones largas y disco IDE físico.
- Las aplicaciones comerciales prioritarias y validación física Dell C600
  y TravelMate 250 siguen pendientes. No hay garantía de 486/Pentium/MMX.
- KVM está instalado pero `/dev/kvm` no permite acceso a este usuario WSL.
  El runner funcional admite ahora TCG; no atribuir el fallo KVM al guest.
- USB UHCI con candidato TCG 256 MiB montó BFS4 y llegó a preparación del
  escritorio, pero no llegó a IDLE antes del límite de 90 s. Se conserva el
  timeout en `evidence/classic-usb-uhci-256`. La repetición con límite 240 s
  llegó a IDLE en 39,047 s host, con el mismo hash de disco, en
  `classic-usb-uhci-256-extended`. Esta variación impide afirmar tiempos
  estables. Solo valida ese arranque virtual, no una BIOS/USB física.
- Full permanece en su ruta original. No se cambió la selección predeterminada,
  el instalador ni una VM abierta del usuario. No instalar candidatos incompletos.
