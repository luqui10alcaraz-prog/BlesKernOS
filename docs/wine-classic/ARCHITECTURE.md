# Arquitectura observada

Inspección de fuentes locales, 2026-11-28. Wine upstream 11.0 fijado por tag y
SHA-256 en `ports/wine/versions/wine-11.0.json`. Es una capa ABI Win32/Unix i386;
no emula el procesador. El port mantiene una ruta PE heredada independiente.

Ruta upstream: aplicación nativa/asociación → `ports/tinyx/wine-launch.c` →
TinyX y Wine ELF i386 con glibc en `/WINEGATE/lib` → ntdll/cargador PE upstream,
resolución de importaciones y DLL → llamadas Linux int 0x80 →
`kernel/linux/i386_*.inc`, VFS, tareas y memoria BlesKernOS.
El cargador ELF del kernel y Wine resuelven formatos diferentes; la API Win32
heredada no sustituye las DLL upstream.

`wineserver` coordina objetos/sincronización de Wine mediante IPC Unix. Registro
persistente en `/WINEGATE/prefix/{system,user,userdef}.reg`; no sustituirlo por
un prefijo simulado ni eliminar servicios sin observar la aplicación real.
El launcher todavía admite `--warmup` explícito y wineserver persistente.
Sin embargo `kernel/core/kernel.c` ya no precarga Wine y `admin_init` deshabilita
su servicio automático. Es comportamiento previo a este proyecto.
`kernel/include/wine_policy.h` y el guard de `elf_loader.c` aún impiden lanzar
los ejecutables habituales con RAM física <=128 MiB, tanto manual como autoinicio.
No quitar ese guard para aparentar compatibilidad de 32 MiB.

USER32/GDI/winex11 usan X11/TinyX. El puente de superficies `/dev/blesgfx` valida
propiedad, dimensiones y buffers antes de publicar hacia Vision/compositor.
LBS sirve a las aplicaciones y servicios nativos; Wine/glibc conservan su ABI
Unix. No se puede enlazar una DLL upstream con LBS sin adaptar ABI y ciclo de vida.

El GLX local usa `libbkvirgl.so.8` cuando hay transporte VirGL y conserva
`libbkmesa.so.1`/Mesa 3.5 y sus rutas software. WineD3D usa este puente para
Direct3D; retirar D3D moderno por nombre no demuestra que sus módulos compartidos
sean innecesarios para DirectDraw/D3D clásico. La presentación aún copia píxeles
a TinyX. VESA/driver sin 3D no equivale a aceleración. Este trabajo no valida
Intel Gen2 físico ni la ATI de la Dell.

Audio: `ports/wine/audio/build-driver.py` y wineoss adaptan OSS al subsistema
nativo. Red: sockets nativos y traducción Linux son interfaces distintas;
la existencia de la pila LAN de BlesKernOS no demuestra Winsock funcional en Wine.

Memoria: brk bajo demanda, pager/swap, mapas privados y COW, caché de archivos,
tablas de páginas y contadores de `/dev/blesgfx` ya existen. Antes de optimizar,
separar páginas físicas globales de RSS por proceso y de reserva virtual.
Las páginas compartidas pueden figurar en varios RSS; no sumar RSS como RAM real.
No se ha añadido ni validado aquí una nueva política COW/swap.
Para expulsar una página limpia, el paginador calcula el índice de cada
alias a partir del offset en el archivo. El coste de examinar una región
es independiente del número de páginas mapeadas en ella. El marco se
recicla después de revocar las traducciones y si ningún alias activo
está fijado.
Cuando la región E820 termina dentro de la reserva ELF de 128 a 160
MiB, el heap y el pool usan la RAM disponible antes de la reserva.
El reparto protege el mínimo del heap si hay margen para un pool de
al menos 8 MiB. Los datos de la caché BFS4 viven en el heap. En presión
extrema se reduce la tabla de conjuntos y se invalidan las
publicaciones con una generación anterior. Los conjuntos retenidos
conservan sus índices originales.
`pager_clone()` comparte el origen de las vistas de archivo, pero materializa
en el hijo las páginas privadas residentes y las que estaban en swap. La
copia de pila y de imágenes ELF también es explícita. Un fallo de `fork`
por marcos con swap habilitado sigue siendo posible con esta ruta.

Los objetos Linux para señales pendientes, máscaras, acciones y estado
compartido se alojan en marcos de supervisor siempre que el pool tenga
margen. El último objeto devuelve el marco. Si la reserva de marcos
es pequeña, la asignación protegida del heap sigue disponible.

El staging de pintura de Vision es un buffer software. El contrato
histórico expone al cliente las coordenadas y el pitch del escritorio.
Los clientes que pintan con funciones de raster compatibles pueden
pedir una vista compacta respaldada solo por el rectángulo visible. En
800×600×32, una vista histórica solicita 1.920.000 bytes contiguos en
el heap. Los streams XRGB de TinyX usan sus propios buffers y los
controladores tienen sus propios requisitos de DMA.

Los perfiles comparten una fuente y un manifiesto de componentes. Full incluye
todas las DLL, el SDK y los manuales. Classic incluye D3DX9 como parte de su
selección y Core lo ofrece como complemento. D3DX10/11 y D3D12 son complementos
en ambos. Ambos conservan las rutas compartidas de DirectDraw, WineD3D, D3D9,
DXGI y OpenGL. Los destinos `make wine-profile-*` generan cada selección en
una copia de una imagen Full. Los destinos `wine-profile-built-*` instalan
el runtime compilado del perfil en una copia ATA. Full sigue siendo la
fuente predeterminada del CD. `ISO_PAYLOAD_IMG` selecciona la imagen
alternativa al generar una ISO y `WINE.BKL` agrupa el runtime, su prefijo,
los wrappers nativos y los avisos de licencia.
