# Dependencias y componentes

## Comparación de las imágenes instaladas

La lectura de Full, Classic PIC r2 y Core PIC r2 confirmó el respaldo
de USER32, GDI32, OLE, COMCTL32, COMDLG32, RichEdit, MSI, DirectDraw,
DirectInput, DirectSound, OpenGL y WineVDM en las tres imágenes. Para
los módulos clásicos revisados no apareció una dependencia declarada
presente en Full y ausente en los perfiles reducidos. El recorte de
Bluetooth está presente en ambos y el de D3DX9 versionado en Core.
Copias de los PE acompañantes siguen en el prefijo base. El inventario
del runtime usa los respaldos instalados en `/OPT/WINE` y `/WINEGATE/LIB`
y verifica importaciones normales, diferidas y reenvíos de exportación.
La cobertura dinámica se registra en la matriz de compatibilidad.
[Inventario comparativo](evidence/priority-memory-2026-11-29/installed-win32-dependencies.json).

Las observaciones runtime, el primer recorte de arranque y la comparación
controlada de Core y Classic se siguen en [recortes internos](INTERNAL_RUNTIME.md).

Para reproducir la matriz de RAM, distinguir el medio Core reducido
por componentes del Core compilado con PIC. La serie que llegó a 200 MiB
usa el medio reducido con SHA-256 `13d21abf75d06e0c938ec8add8ceb9d8bb003400b968ecc68d963b37ad1fec8d`.
La serie PIC usa `1ae14641296c0949dc450adc61c2642b8eb35f380d5101e707f971fe848051b2`
y el launcher y los fixtures identificados en cada ensayo. Un nombre de
perfil por sí solo no identifica el conjunto de binarios o el prefijo.

El build de Wine i386 usa `-march=pentium3 -mfpmath=387`. La
variante experimental `--memory-pic` cambia el código de las DLL
ELF y elimina los destinos de relocación de texto de los módulos
observados. Las relocaciones de módulos PE y el cierre de
dependencias se comprueban por separado. Los ensayos de esta
reanudación se ejecutaron con TCG Pentium III.

El inventario extendido lee `__wine_spec_nt_header` en los ELF i386. Su
tabla de importaciones identifica, por ejemplo, la cadena DirectDraw →
WineD3D → OpenGL y la dependencia de DirectDraw en UCRT. El PE acompañante
de DirectDraw no contiene esas importaciones. Se registraron 802 cabeceras
Wine embebidas en el paquete original y cero errores de análisis en ese paquete.

Los complementos v1 se limitan a D3DX9 versionado, D3DX10/11 y D3D12.
El verificador bloquea la eliminación si un módulo retenido importa alguna
de las DLL omitidas. Los inventarios nuevos cubren importaciones normales y
diferidas y destinos de exportaciones reenviadas. Las cargas por nombre,
el registro y la activación dinámica requieren evidencia adicional de
compatibilidad. D3D9, DXGI, WineD3D y los compiladores de shaders se
conservan, igual que las DLL internas de NT.

El inventario `evidence/package-original.json` enumera 4707 archivos, tamaños,
hashes, 1642 PE32, 884 ELF32 y 107 MZ no PE. Se analizaron importaciones PE
normales y diferidas y DT_NEEDED de ELF32 sin errores de parsing en este snapshot.
Son conteos de archivos, no DLL cargadas ni módulos únicos en ejecución.
El prefijo contiene copias de algunas DLL de la instalación; las coincidencias
por hash no autorizan reemplazarlas por enlaces: hay que validar actualización,
permisos, escrituras y semántica del filesystem.

El cierre estático no cubre LoadLibrary/GetProcAddress, dlopen, COM, registro,
plugins, drivers ni ramas condicionales. `graphics/glx.c`, por ejemplo, carga
dinámicamente VirGL, Mesa o la alternativa opcional OSMesa. Deben combinarse
trazas guest, imports y componentes explícitos antes de retirar runtime.

El build actual deshabilita Vulkan, Wayland, GStreamer, FFmpeg, CUPS, PulseAudio,
D-Bus, USB/udev y otros paquetes mediante configure. Algunas DLL relacionadas
pueden seguir construyéndose; el flag no demuestra ausencia de cada archivo.
El paquete local fue generado antes de algunos cambios actuales del manifiesto:
conservar sus metadatos de build y no identificarlo solo por el tag 11.0.

Dependencias directas/indirectas ELF y los intérpretes reales se consultan en el
inventario. Incluye glibc, X11/extensiones, fuentes/Fontconfig/FreeType,
compresión, libstdc++, Mesa/VirGL y sus dependencias. No se enlaza libc del
host en el guest por accidente; PT_INTERP/RUNPATH se adaptan al empaquetar.

NTDLL, KERNEL32, USER32, GDI32, ADVAPI32, SHELL32, COMCTL32, COMDLG32,
OLE/COM, MSVCRT, WinMM, DirectDraw, sonido/entrada/3D, Winsock y OpenGL
permanecen en el componente runtime. Ni NT interno, Win16 ni instaladores
se certifican por su sola presencia. No se incorporan stubs de éxito falso.

`versions/classic-profiles.json` define dependencias de componentes y un único
empaquetador resuelve su cierre (rechaza ciclos y nombres desconocidos).
`runtime` conserva todos los archivos que no se clasifican explícitamente:
`sdk` contiene cabeceras, archives .a de Wine, herramientas de desarrollo y
aclocal; `manuals` contiene share/man. Se pueden reañadir con
`--with-component sdk --with-component manuals`. Full conserva los tres.
Las licencias y metadatos de build se copian siempre, fuera del rootfs medido.

Compilación actual: GCC/G++ multilib, binutils i386, flex, bison, make,
NASM, patchelf y desarrollo X11/FreeType/Fontconfig/OpenGL. El build no es
hermético ni hay prueba de reproducibilidad bit a bit. No se retira una
dependencia del host basándose únicamente en este inventario de distribución.
