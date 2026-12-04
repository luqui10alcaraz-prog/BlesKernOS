# Lanzamiento, modos y puntero de Half-Life

## Referencia

Se congeló una copia del disco de 3 GiB con Half-Life 1.1.0.8 instalado
en `build/wine-halflife-followup/reference.img`. Las pruebas arrancaron
copias con snapshot. La confirmación auditiva del usuario corresponde a
su sesión manual con WHPX, AC97 y DirectSound de Windows. Las capturas
automatizadas de este informe usan AC97 WAV en QEMU.

`INICIAR.BAT` abría el juego con `-soft -window -w 640 -h 480`. El
modo de la partida seguía guardado como 400 × 300. Al guardar
`EngineType=0`, `EngineModeWindowed=1`, `EngineModeW=640` y
`EngineModeH=480` en los ajustes normales de Half-Life, el EXE llegó a
Black Mesa a 640 × 480 sin argumentos. El candidato deja estos valores
editables desde el juego. El código de lanzamiento no comprueba el
nombre del ejecutable.

## Accesos directos y Ejecutar

Explorer y Ejecutar reconocen `.lnk` y `.cmd`. Ejecutar conserva rutas
absolutas con letra de unidad. El lanzador usa el directorio del EXE si
la unidad se puede resolver al directorio correspondiente en el prefijo.

En el control de `.lnk`, ShellExecute resolvió correctamente el
ejecutable, los argumentos y el directorio. La llamada intermediaria
perdió el handle de la aplicación iniciada al retornar del menú de
contexto, y la sesión gráfica se cerró. El cliente Win32 común abre el
acceso por `IShellLinkW`, usa sus argumentos y su directorio y espera al
proceso real cuando ShellExecute devuelve su handle. El acceso original
del instalador pasó las cinemáticas, abrió el menú y ejecutó Hazard
Course en la prueba de la corrección.

## Entrada y modos

El servidor X movía su cursor con el recentrado de Wine, pero Vision
seguía publicando coordenadas absolutas desde la posición anterior.
Una solicitud nueva traduce el recentrado de la raíz X a la superficie
nativa enfocada. El kernel valida que la solicitud provenga del
servidor dueño de la superficie y que el destino quede dentro de la
ventana y del escritorio. La operación no instala un grab global.

En la prueba PS/2, se enviaron 12 paquetes idénticos de +35 píxeles
después de recentrar mediante `SetCursorPos`. En el control, la
posición llegó al borde con +495 píxeles y no hubo ciclos válidos.
Con la corrección, TCG entregó 12 de 12 movimientos exactos. En dos
repeticiones WHPX se observaron 10 y 6 movimientos exactos. Los demás
llegaron en pares de 0 y +70, con el mismo desplazamiento total. En
Hazard Course, siete movimientos de +120 produjeron un giro visible
sin agotar el ancho del escritorio. El ensayo no valida captura
exclusiva de DirectInput ni entrada de una tableta absoluta.

TinyX anuncia los modos que caben en su framebuffer y aplica el
tamaño seleccionado al viewport X con el stride existente. La prueba
de Win32 cambió a 400 × 300 y 640 × 480, leyó ambos modos activos y
restauró el modo inicial. El diálogo Video modes de Half-Life mostró
640 × 480 seleccionado en Software. Los modos mayores que caben en la
lista del motor no prueban que quepan en el escritorio nativo. El
escritorio probado es de 800 × 600 y el framebuffer ventana de TinyX
es de 760 × 536.

## Regresión y mediciones

Notepad, WordPad y WineMine abrieron, respondieron a un mensaje de
ventana y salieron con código 0 con el TinyX actualizado. Pasaron las
pruebas host de asociaciones de Explorer y raster de Vision.

La medición del escritorio en reposo a 256 MiB con WHPX fue de
22.431 KiB usados en ambas imágenes. Una muestra llegó al reposo a
los 16,00 s y la otra a los 15,97 s de reloj del host. La diferencia no
establece un cambio de rendimiento. TCG entregó el ensayo de modos
y puntero en 38,30 s de host, incluyendo arranque y carga de Wine.
Se observó señal en la captura AC97 WAV de las cinemáticas. En el
tramo final de Hazard Course la captura tuvo 10 s de ceros digitales.
Se mantuvo el driver de audio de la referencia. La continuidad del
audio en la partida sigue sin verificarse.

La imagen para validación local está en
`build/wine-halflife-followup/core-pic-halflife-3GiB.img`.
[Resultados y capturas](evidence/halflife-input-2026-11-29/result.json).

Quedan pendientes la captura exclusiva y el cambio de foco bajo
carga, pantalla completa física, 800 × 600 y 1024 × 768, guardado y
carga, disparos, juegos prolongados, FPS y tiempo de cuadro, latencia,
memoria recuperada al salir, medición de continuidad del audio en
partida y validación física. Software es el renderizador funcional
verificado. OpenGL y Direct3D quedan como pruebas separadas.
