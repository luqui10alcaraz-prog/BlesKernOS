# Lector BFS4 para Windows

Explorador portátil con WinForms/.NET Framework 4.x. Lee el BFS4 actual de
BlesKernOS 0.10 desde archivos de imagen y dispositivos físicos. Permite
navegar carpetas, ver texto y extraer archivos individuales a Windows. Incluye
un acceso directo para `/ATI_BOOT.TXT`. No instala un controlador ni monta una
letra de unidad. No cambia el kernel ni las imágenes del sistema.

La versión 1.1 presenta el botón **Discos físicos y USB…**. El selector muestra
número de disco, modelo, interfaz, capacidad y ruta física, permite actualizar
la lista después de conectar un USB y conserva la selección si el dispositivo
sigue conectado. Nunca selecciona/abre un disco automáticamente. Si la sesión
no está elevada, abrir un dispositivo seleccionado relanza el lector mediante
el consentimiento UAC de Windows; cancelar deja abierto el lector original.

La enumeración nativa usa [QueryDosDeviceW de Microsoft](https://learn.microsoft.com/es-es/windows/win32/api/fileapi/nf-fileapi-querydosdevicew)
y filtra nombres `PhysicalDriveN`; no depende de letras de unidad. WMI agrega
modelo, interfaz y capacidad. Si WMI falla, la lista nativa sigue disponible,
con un aviso y número de disco. Enumerar no abre los dispositivos ni lee sus
sectores. El escaneo corre fuera del hilo de la interfaz.

Las instrucciones para el usuario están en [LEEME.txt](LEEME.txt).

## Compilar y comprobar

Desde la raíz del proyecto, en Windows:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/bfs4_windows/build.ps1
py -3 tests/platform/test_bfs4_windows.py --ui
```

La compilación utiliza el `csc.exe` de .NET Framework instalado en Windows;
no descarga dependencias. El programa distribuido no necesita Python.
El ejecutable y LEEME quedan en `build/bfs4-reader-windows/`. Las pruebas
generan un informe JSON y una captura de la interfaz en su subdirectorio
`tests/`. Las pruebas abren únicamente imágenes, nunca discos físicos.

## Lectura y validación

El formato se interpreta según `kernel/drivers/storage/bfs4.c`,
`tools/bfs4.py` y `tools/bfs4_journal.py`. Admite una supermanzana directa,
el área de arranque de 4096 sectores y las cuatro particiones MBR primarias.
Respeta el límite de cada partición; no busca firmas por todo el disco.
No admite GPT, particiones extendidas ni contenedores VHD/VDI/QCOW2.

Comprueba versión, geometría, CRC de supermanzana e inodos, bitmaps de
metadatos y asignación de extents, extents directos e indirectos sin
solapamiento, nombres, padres, raíz y conectividad del árbol. Los enlaces
se muestran como datos y no se siguen. El journal selecciona la cabecera
válida más reciente, incluso con wrap del contador; las transacciones
activas y los journals dañados se rechazan. Un volumen DIRTY con metadatos
coherentes se puede leer con aviso. No recupera el journal ni verifica el
contenido de los archivos, que no tiene checksum en BFS4.

Para dispositivos se usa `CreateFileW` con **GENERIC_READ** y `OPEN_EXISTING`;
compartir escritura permite abrir el dispositivo, pero no concede acceso de
escritura a este lector. Las únicas llamadas `DeviceIoControl` consultan
geometría y longitud. Las lecturas usan posición y longitud alineadas al
sector lógico y un buffer de `VirtualAlloc`. Las reglas de acceso directo
están documentadas en [CreateFile de Microsoft](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilew#physical-disks-and-volumes).
No se llama a `WriteFile` sobre dispositivos, ni se bloquean/desmontan/formatean.

Las imágenes se abren con `FileAccess.Read` y `FileShare.Read`: otra aplicación
no puede tenerlas abiertas para escritura durante la inspección. La extracción
escribe un temporal nuevo en la carpeta de destino y lo renombra al terminar;
rechaza dispositivos como destino, la imagen de origen y archivos existentes.

## Verificación realizada

El test usa el ejecutable distribuido, no una reimplementación de su parser.
Construye imágenes BFS4 con el empaquetador existente y modifica copias para
probar corrupción. Cubre archivos vacíos, UTF-8, subcarpetas, contenido binario
de más de 1 MiB, nueve extents fragmentados con tabla indirecta, límites MBR,
CRC, nombres con traversal, ciclos, solapamientos, journal y conservación del
origen/destino. También lista las imágenes ATA y USB de diagnóstico cuando
están disponibles y abre la interfaz real para previsualizar el TXT.

El informe distingue expresamente estas pruebas de la lectura física, que
necesita comprobarse con el dispositivo del usuario. Para hacerlo: apagar
BlesKernOS normalmente, conectar el medio, ejecutar el lector como
administrador, elegir el modelo/capacidad y extraer el TXT. Cancelar cualquier
aviso de Windows que proponga formatear o inicializar ese medio.
