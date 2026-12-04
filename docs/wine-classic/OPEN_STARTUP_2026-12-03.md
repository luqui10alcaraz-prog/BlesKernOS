# Aperturas durante el arranque de Wine, 2026-12-03

La traza W3 registró 3.667 aperturas hasta el primer marco. `sys_linux_openat` consultaba siempre si el último componente era un enlace, aunque el resultado solo se utiliza para `O_NOFOLLOW` y la combinación `O_CREAT|O_EXCL`. El cambio omite esa consulta para las aperturas restantes: `vfs_stat` y `vfs_open` siguen resolviendo el enlace como antes.

En QEMU TCG, Pentium III, una vCPU, 192 MiB, IDE, prefijo preparado y wineserver inicialmente detenido, se usó el mismo kernel control, imagen y launcher, con orden ABBA. Los cuatro ciclos pasaron escritura, portapapeles y cierre:

| Orden | Kernel | Primera superficie | Píxeles publicados host | Primer carácter host |
| --- | --- | ---: | ---: | ---: |
| 1 | Control | 15,140 s | 15,584 s | 16,074 s |
| 2 | Candidato | 14,350 s | 14,805 s | 15,099 s |
| 3 | Candidato | 14,480 s | 14,821 s | 15,264 s |
| 4 | Control | 17,530 s | 18,068 s | 18,809 s |

Las parejas favorecen al candidato, aunque son pocas y el tiempo incluye variación del emulador. El primer carácter es una observación del host que incluye automatización. Una sonda Linux en el invitado verificó enlace normal y colgante, `O_NOFOLLOW`, `O_CREAT|O_EXCL` y `O_DIRECTORY`. La primera versión de la sonda falló al intentar usar `/tmp` antes de crearlo; la versión corregida pasó. La prueba no cubre todas las carreras ni sustituye pruebas en hardware físico. Evidencia: `/home/lucas/bk-wine-desktop-ready-20261203/open-*`; control `182e6582e29922e9e7d0705b723eeb5c68417f7628e3502be74298322512c647`, candidato `e600b52a6eb634785aa4f4f50d2fe2c070b259a98b2065293d63e46ddf3843f1`.
