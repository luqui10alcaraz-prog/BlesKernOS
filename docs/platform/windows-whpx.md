# BlesKernOS en Windows con WHPX

Revisión: 28 de octubre de 2026. Se probó QEMU nativo para Windows, sin WSL
ni TCG para ejecutar las máquinas de esta validación.

## Ejecutar

Desde la raíz del repositorio:

```powershell
.\tools\run_windows.cmd
```

El lanzador busca `qemu-system-i386.exe` en PATH o en
`C:\Program Files\qemu`. Windows Hypervisor Platform debe estar disponible.
Se usa WHPX, CPU Westmere, máquina PC, dos CPU, 256 MiB y VMware SVGA.

Para ejecutar la candidata optimizada:

```powershell
.\tools\run_windows.cmd -Image .\build\optimization-2026-10-28\bleskernos-ata-optimization.img -CPUs 4
```

Las imágenes ATA son discos completos para `-drive ... if=ide`; no seleccionar
la imagen USB para este comando de arranque ATA.

Los cambios del disco son temporales (`-snapshot`). Para conservar archivos
de la sesión, ejecutar con `-Persistent`. El wrapper `.cmd` habilita la
ejecución de su script PowerShell únicamente para ese proceso; no cambia la
política de ejecución de Windows ni las características del hipervisor.

También acepta `-MemoryMB 512`, `-Video std`, `-Qemu ruta\qemu-system-i386.exe`
y `-SerialLog ruta\serial.log`. Para diagnósticos existen `-Headless` y
`-QmpPort`, que sólo escucha en `127.0.0.1`. Un QEMU sin WHPX produce un error
explícito; no se sustituye silenciosamente por TCG.

## Fallo reproducido y corrección

En Windows 11 Pro, build 26100, QEMU
`10.1.94 (v10.2.0-rc4-12104-gb2a6201393)`, se reprodujo con:

```powershell
qemu-system-i386 -accel whpx -smp 2 -m 256 -vga vmware -snapshot -drive file=build/optimization-2026-10-28/bleskernos-ata-optimization.img,format=raw,if=ide -display none -serial stdio -no-reboot -no-shutdown
```

QEMU informa:

```text
WHPX: setting APIC emulation mode in the hypervisor
whpx: injection failed, MSI (0, 0) delivery: 0, dest_mode: 0, trigger mode: 0, vector: 0, lost (c0350005)
```

El registro del guest deja de avanzar en la espera F8 de recuperación,
antes de cargar el escritorio. `query-status` aún dice `running`, por lo
que ese estado por sí solo no demuestra que el sistema siga progresando.

La configuración que evita el fallo reproducido es:

```powershell
qemu-system-i386 -accel whpx -machine pc,kernel-irqchip=off -cpu Westmere -smp 2,sockets=1,cores=2,threads=1 -m 256 -vga vmware -snapshot -drive file=build/bleskernos-ata-user.img,format=raw,if=ide,index=0 -boot c -serial stdio -no-reboot -no-shutdown
```

`kernel-irqchip=off` cambia la implementación del controlador de interrupciones.
La CPU sigue acelerada por WHPX y el guest mantiene PIC/PIT y LAPIC para SMP.
No se deshabilita SMP ni se reemplazan los temporizadores del kernel. La
corrección queda en el perfil de lanzamiento Windows, sin aplicar una política
de virtualización al hardware físico de la Dell ni al resto de los backends.

No se cambió la versión instalada de QEMU. La corrección está validada para
la versión indicada, no para todas las versiones futuras. La documentación
actual de QEMU corresponde a una rama posterior y describe otros defaults.

Referencias primarias:

- [QEMU: Windows Hypervisor Platform](https://www.qemu.org/docs/master/system/whpx.html).
- [QEMU: opciones de ejecución](https://www.qemu.org/docs/master/system/invocation.html).

## Validación

Se confirmó arranque con el controlador emulado en 1, 2 y 4 CPU sobre la
candidata optimizada. En SMP, el registro informa todos los AP online y el
scheduler por runqueue activo. La configuración que falla y las configuraciones
corregidas usan `-snapshot` y no modifican el disco fuente.

| Caso nativo Windows/WHPX | Resultado |
|---|---|
| Candidata, VMware SVGA, una CPU | RAMTEST completo: PASS |
| Candidata, VMware SVGA, dos CPU | RAMTEST completo y 2/2 CPU online: PASS |
| Candidata, VMware SVGA, cuatro CPU | RAMTEST completo y 4/4 CPU online: PASS |
| Imagen habitual, VGA estándar, una CPU | Escritorio y reposo: PASS |

RAMTEST comprobó asignación y liberación de RAM, 256 ciclos de contextos
gráficos, apertura de aplicaciones y cambios de profundidad de color. Estas
pruebas validan ejecución funcional; no son mediciones de FPS ni certifican
todas las aplicaciones Wine/3D.

La prueba automatizada nativa es:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\platform\test_windows_whpx.ps1 -Image .\build\optimization-2026-10-28\bleskernos-ata-optimization.img
```

Por defecto prueba 1/2/4 CPU y exige `[BKBOOT] DESKTOP RELEASED`, todos los AP online,
ausencia de fallos del guest y estado de ejecución. Guarda serial, registros,
captura y resultado JSON. Utiliza el mismo lanzador y rutas absolutas con
espacios, incluidos QEMU en Program Files y el directorio de este repositorio.

Con una copia de prueba que tenga `RAMTEST.BEX` en el startup, se puede exigir
`-CompletionMarker '[RAMTEST] DONE result=PASS'` para verificar también los
256 ciclos de contextos gráficos, asignación/liberación de RAM, aplicaciones
y los modos gráficos disponibles. Los resultados de esta validación están en
`build/whpx-2026-10-28/`; el disco de prueba se prepara en una copia de la
candidata con `prepare_smoke.py`, usando las fixtures ya compiladas.

No se cambió el kernel ni se regeneraron imágenes por esta corrección de
lanzamiento. El caso por defecto con el controlador del hipervisor queda
registrado como fallido; no se considera reparada esa implementación de QEMU.

## Revalidación Windows nativo: 2 de diciembre de 2026

El lanzador mantiene WHPX con `kernel-irqchip=off`. Se confirmó el escritorio con
VMware (1/2/4 CPU, 256 MiB; 1 CPU, 128 MiB), VGA estándar, Cirrus, Virtio 2D,
AHCI y una imagen Full PIC a 192 MiB. La matriz usó snapshots; se verificaron
los AP online y la respuesta gráfica al ratón. El menú Inicio se verificó
visualmente en VMware 2 CPU. Evidencia: `build/whpx-matrix-dec02/`.

Opciones adicionales del lanzador:

```powershell
.\tools\run_windows.cmd -Video virtio -Storage ahci -CPUs 2
.\tools\run_windows.cmd -Video cirrus -CPUs 1
.\tools\run_windows.cmd -Video virtio-gl -CPUs 2
```

El perfil `virtio-gl` selecciona SDL/OpenGL (`virtio-vga-gl`). En esta máquina
GTK/OpenGL terminó antes de emitir serial del guest; SDL llegó a DESKTOP RELEASED,
con transporte VirGL activo y ocho pruebas internas PASS. QMP `screendump`
respondió `no surface` en ese modo, por lo que no se verificó visualmente y el
perfil no acepta `-Headless`. No implica validación de todas las aplicaciones 3D.

La prueba nativa acepta `-Storage`, `-MemoryMB` y los perfiles de vídeo 2D.
El marcador anterior `[RAM:IDLE]` no es uniforme entre las imágenes; se usa
`[BKBOOT] DESKTOP RELEASED` por defecto. La prueba con Virtio 2D + AHCI y 2 CPU
pasó con el lanzador actualizado (`build/whpx-native-ahci-virtio-dec02/`).
No se modificó el kernel ni las imágenes de origen.
