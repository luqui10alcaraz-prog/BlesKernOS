# Calidad de reproducción AC97

La prueba usa Core PIC y el kernel con compactación del paginador en el
mismo host Windows. La topología principal es WHPX con la máquina PC,
`kernel-irqchip=off`, una CPU Pentium III, 256 MiB, disco IDE y VMware
SVGA. Se usan imágenes desechables y discos en snapshot. La captura WAV
del dispositivo emulado y el ensayo con DirectSound de Windows son
configuraciones distintas.

## Diagnóstico

Wine 11.0 lleva waveOut y DirectSound a su controlador OSS y de allí a
`/dev/dsp`. El puente de BlesKernOS promediaba L/R, cuantizaba a U8 y
reiniciaba la fase de remuestreo en cada escritura. Entregaba bloques de
4410 muestras a la API de clips nativos. AC97 podía finalizar la lista DMA
entre bloques. Un ejecutable Linux i386 nativo, sin Wine, abrió el mismo
`/dev/dsp` y reprodujo el WAV usado por el ejecutable Win32. El control
nativo también perdió la separación de canales. Eso ubica este defecto
antes del dispositivo emulado y del backend de QEMU.

La ruta de flujo continuo conserva S16 estéreo y remuestrea a 48 kHz con
interpolación lineal. La fase y la última muestra sobreviven a las
escrituras parciales. El puente sigue asignando 16 KiB por dispositivo
abierto. AC97 incorpora el flujo en los descriptores existentes, con dos
fragmentos de hasta 1024 frames, y avanza LVI sobre el mismo anillo. CIV y
PICB informan la posición. Los controladores de clips conservan su ruta
U8 y la interfaz de registro de binarios DVR sigue siendo compatible.
La capacidad del anillo de flujo es de 42,7 ms. La latencia hasta el
dispositivo de reproducción de Windows requiere una medición aparte.

## Pruebas

La señal incluye 440 Hz a la izquierda, 1000 Hz a la derecha y 250 ms de
silencio digital cada 4 s. Las tres rutas repiten el archivo 16 veces.
El analizador ajusta ambas frecuencias, sus armónicos y la separación
entre canales en ventanas de 10 ms. Detecta caídas de nivel y saltos de
fase. Una onda periódica permite identificar discontinuidades, pero no
contar inequívocamente cada muestra perdida o duplicada.

El reproductor nativo es `tests/userland/native_oss_quality.c`. El mismo
WAV se usa en `tests/userland/wine_audio_quality.c` para waveOut y para un
buffer secundario DirectSound en bucle. `tests/kernel/audio_quality.py`
genera y analiza el estímulo. `tests/kernel/stage_audio_quality.py` monta
los programas en una copia de la imagen. El analizador requiere NumPy.

La prueba se ejecuta desde PowerShell con la imagen preparada.

```powershell
$work = 'build/wine-audio-quality'
py -3 ports/wine/scripts/classic-boot-baseline.py `
  --image "$work/waveout-v3-quiet.img" --out "$work/waveout-repeat" `
  --accel whpx --cpu pentium3 --ram 256 --video vmware --capture-ac97 `
  --seconds 190 --until '[WINE:STAGE] TARGET exited' `
  --require '[AUDIO] QUALITY PASS playback completed'
py -3 tests/kernel/audio_quality.py analyze "$work/waveout-repeat/audio.wav" --start-after 12
```

El límite `--start-after` se ajusta entre el sonido de arranque y el
comienzo del estímulo según la captura. La marca de API y el resultado
del analizador se registran por separado. Para probar el backend de
Windows se usa `--audio-backend dsound`. En esa modalidad la grabación
del monitor QEMU se toma antes de la salida física de Windows.
[Referencia de QEMU para la captura del monitor](https://www.qemu.org/docs/master/system/monitor).

## Primer A/B en WHPX

| Ruta | Variante | Tiempo del host desde el estímulo | CPU del proceso QEMU | Calidad |
|---|---|---:|---:|---|
| Nativa OSS | Control | 65,69 s | 2,09 s | Mono duplicado, el silencio no se mantuvo en las ventanas esperadas |
| Nativa OSS | Estéreo continuo | 65,69 s | 1,95 s | 0 caídas, 0 saltos de fase, 0 RMS durante el silencio. THD 0,006 % / 0,007 % |
| Wine waveOut con muestreo por serie | Control | 151,25 s | 97,48 s | Agotó el plazo, con mezcla de los dos canales |
| Wine waveOut con muestreo por serie | Estéreo continuo | 119,14 s | 68,27 s | API completada y separación recuperada. Hubo huecos en la señal |

Los resultados nativos se calcularon desde 10 s en las dos capturas para
excluir el sonido de arranque. La captura waveOut de control necesitó
restaurar los campos de tamaño RIFF y data después de un cierre forzado.
El runner ahora cierra QEMU por QMP para finalizar el WAV. El muestreo
de procesos y memoria por serie añade trabajo al invitado a intervalos
regulares. Las pruebas con el lanzador de audio simplificado aíslan
ese efecto.

Con el lanzador simplificado en WHPX, waveOut sin los cambios tardó
112,08 s desde la marca de inicio hasta el cierre de la API. La ruta
continua con fragmento OSS anunciado de 10 ms tardó 64,94 s. La captura
recuperó los canales, con fuga cruzada inferior a 0,002 %, y el analizador
todavía detectó discontinuidades. DirectSound secundario también
completó la API con el lanzador instrumentado, con cortes en la captura.
Con el fragmento OSS de 20 ms, Wine dispone de margen para rellenar
el flujo en más de un tick de un Pentium III. El puente anuncia este
fragmento sobre la misma reserva de 16 KiB. En WHPX, waveOut tardó
64,69 s y pasó el análisis con una ventana de 10 ms bajo el umbral,
sin intervalos extra de ceros digitales de 10 ms o más, sin saltos
de fase, sin clipping y con RMS cero durante el silencio.
La separación cruzada de canales quedó por debajo de 0,002 %. El tiempo
de CPU de QEMU durante este ensayo fue 11,69 s, frente a 16,53 s
en el control con el mismo lanzador. Son medidas de una ejecución por
configuración.

La repetición nativa a 128 MiB con el flujo continuo pasó el análisis.
La política ordinaria de Wine exige más de 128 MiB instalados.
[Comandos ejecutados, hashes, marcadores y análisis](evidence/audio-quality-2026-11-29/results.json).

## Compatibilidad pendiente

- El buffer secundario DirectSound en bucle terminó el ensayo de 64 s
  con WHPX y la salida DirectSound de Windows. La captura del monitor
  conservó ambos canales y registró cinco silencios extra de 10 ms o
  más, con 170 ms acumulados. Con la misma imagen y el backend WAV hubo
  12 silencios extra y la API no completó antes de 160 s. Los huecos
  también aparecen con el backend WAV.
- La prueba corta de volumen de DirectSound registró la reducción real
  de 6 dB en la captura. El pico izquierdo pasó de 4197 a 2098 y volvió
  a 4197 al restaurar el volumen. Con dos buffers secundarios sonaron
  los dos tonos, con cortes en la captura.
- En waveOut, la prueba corta de pausa no cumplió la comprobación de
  posición y reanudación. Es un caso separado de la reproducción
  continua. [Contrato de waveOutPause](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/nf-mmeapi-waveoutpause).
- En Windows TCG y 192 MiB, waveOut llegó a la primera señal y la
  ejecución de 190 s quedó sin completar. La señal reconocida abarcó
  7,11 s. En la prueba corta de DirectSound, el arranque de Wine consumió
  casi todo el plazo de 90 s. Falta aislar el efecto de temporización,
  la paginación y la carga del runtime en TCG.
- Las ventanas por debajo del umbral, silencios extra y saltos de fase
  describen lo capturado. No se recogió un contador A/B de FIFO del
  controlador ni latencia desde la API hasta los altavoces.
- Pasaron las pruebas host de raster de Vision, asociaciones de
  Explorer, fragmentos AC97 y conversión OSS. Falta la captura bajo
  carga gráfica y de disco sostenida.

Half-Life queda pendiente por espacio disponible en la imagen. La
validación auditiva del dispositivo de Windows y la prueba física en
Pentium III o Pentium 4 son independientes de los archivos capturados.

## Imagen manual

La imagen `build/wine-audio-quality/core-pic-audio-whpx.img` conserva
el inicio habitual de Vision y añade `WAVEOUT.EXE`, `DSOUND.EXE` y
`QUALITY.WAV` en `/SYSTEM/TEST`. BFS4 verificó la imagen y el arranque
WHPX llegó a Vision. El comando se ejecuta desde el repositorio.

```powershell
$disk = (Resolve-Path 'build/wine-audio-quality/core-pic-audio-whpx.img').Path
& 'C:\Program Files\qemu\qemu-system-i386.exe' `
  -accel whpx -machine pc,kernel-irqchip=off -cpu pentium3 -smp 1 -m 256 `
  -drive "file=$disk,format=raw,if=ide" -snapshot -vga vmware -display gtk `
  -audiodev dsound,id=ac97out -device AC97,audiodev=ac97out `
  -nodefaults -nic none -serial "file:${disk}.log" -no-reboot -no-shutdown
```

El hardware AC97 emulado usa la salida DirectSound de Windows en este
comando. [Opciones de audio de QEMU](https://www.qemu.org/docs/master/system/invocation.html).
