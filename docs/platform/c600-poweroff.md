# Apagado en Dell Latitude C600 — 2026-10-29

## Fallas confirmadas por código

El botón «Apagar» ejecutaba `cli`, `outw` y `hlt` en
`system/desktop/deskbar.c:deskbar_power_off`. Vision se ejecuta en Ring 3:
esas instrucciones son privilegiadas y pueden disparar una excepción #GP.
Además, esa ruta omitía `vfs_sync_all` y escribía en tres puertos elegidos por
emulador, sin consultar el firmware del equipo.

La API `kernel/api/api.c:bk_sys_shutdown` sí sincronizaba el filesystem, pero
su único mecanismo de apagado era `outw(0x604, 0x2000)`: el puerto de un
controlador ACPI emulado por QEMU no describe el controlador de una Dell real.
No se dispone del mensaje exacto de error de la Dell para atribuirle #GP
mediante un registro; la ejecución privilegiada en el botón está confirmada
directamente en el código.

## Corrección

El botón llama a `bk_sys_shutdown` por el puente de API existente. El kernel
conserva la sincronización previa y descubre RSDP → RSDT → FADT → DSDT, con
checksums, límites de tabla y validación de rangos físicos existentes. En
`kernel/arch/x86/acpi_pm.c`, `pm_s5_parse` obtiene PM1A/B y SMI del FADT;
`pm_aml_walk` reconoce un objeto raíz estático `Name (_S5, Package (...))`.

El lector admite enteros AML Zero/One/Byte/Word/DWord/QWord, longitudes de
paquete de hasta cuatro bytes y `Scope (\)`. No busca la secuencia `_S5` a
ciegas: salta métodos, buffers, paquetes, strings, fields y scopes de dispositivos,
y rechaza datos truncados, valores de tipo mayores que siete y declaraciones
duplicadas. La profundidad está acotada a dieciséis. Las direcciones extendidas
GAS y X_DSDT, si existen, tienen precedencia sobre las heredadas.

La ruta soportada usa registros PM1 de 16 bits en espacio System I/O. Si SCI_EN
está desactivado solicita ACPI mediante SMI_CMD/ACPI_ENABLE y espera con un
presupuesto finito que no depende del PIT ni de interrupciones activas. Después
conserva los bits ajenos a SLP_TYP/SLP_EN, escribe el tipo S5 de A/B, vacía cachés
y habilita la transición. No se escriben puertos de emuladores como fallback.
Si falta información compatible, se registra el motivo y se detiene el CPU.

## Alcance y límites

Esta implementación no incorpora un intérprete AML: no ejecuta `_PTS`, `_GTS`,
`_SST` ni objetos `_S5` calculados por métodos, y no extrae `_S5` de SSDT.
El soporte System Memory GAS y Hardware Reduced ACPI queda fuera de este cambio.
Por ello no equivale al soporte de energía completo de Linux o FreeBSD; un
firmware que necesite preparación AML adicional puede requerir una segunda fase.
El apagado físico de la Dell requiere comprobarse con esta candidata.

No se agrega un fallback APM improvisado. El arranque actual no captura la
instalación/entrada BIOS APM de 32 bits, ni existe un thunk de modo real apto para
esa llamada. Linux descubre esos datos y valida descriptores/segmentos antes
de llamar al firmware: sustituir eso por `int 0x15` en modo protegido no sería
un fallback válido. Este cambio tampoco agrega gestión del botón físico de
encendido ni apagado coordinado de múltiples CPU.

## Pruebas reproducibles

```sh
python3 tests/kernel/test_acpi_poweroff.py
python3 tests/kernel/test_pm_clock.py
python3 tests/platform/run_poweroff_smoke.py --image IMAGEN-ATA.img --out SALIDA/pc
python3 tests/platform/run_poweroff_smoke.py --image IMAGEN-ATA.img --out SALIDA/q35 --machine q35
python3 tests/platform/run_poweroff_smoke.py --image IMAGEN-ATA.img --out SALIDA/sin-acpi --no-acpi
python3 tests/platform/run_poweroff_smoke.py --image IMAGEN-ATA.img --out SALIDA/menu --gui
```

La prueba host compila funciones de producción con ASan/UBSan, reemplazando
únicamente las operaciones privilegiadas por registros simulados. Incluye
40.000 entradas AML malformadas, falsos `_S5` en objetos de datos, validación
FADT/GAS/DSDT, timeout SCI, conservación de bits y orden de escrituras PM1A/B.
También comprueba que el botón usa la API y que la sincronización precede S5.
La prueba QEMU crea una copia descartable, instala un programa Ring 3 que llama
a la API y comprueba el apagado del emulador; sin ACPI comprueba un halt limpio.
La imagen original se verifica por SHA-256 antes/después. No se abren discos
físicos. QEMU no prueba los métodos AML específicos de la BIOS Dell.

Resultados iniciales con Pentium III emulado, 256 MiB y un CPU:

| Caso | Resultado |
| --- | --- |
| Prueba host ASan/UBSan y 40.000 AML malformados | PASS |
| Regresión existente de reloj PM ACPI | PASS |
| QEMU PC, llamada desde Ring 3 | S5 real, salida del emulador código 0 |
| QEMU Q35, llamada desde Ring 3 | S5 real, salida del emulador código 0 |
| QEMU PC sin ACPI | Halt limpio, API sin retorno, sin excepción |
| QEMU PC, botón real de Vision por QMP | Menú visible, S5 real y estado `shutdown`, sin #GP |

Evidencia: `build/c600-fluid-2026-10-29/poweroff/qemu-first-{pc,q35,noacpi,gui}/`.
En ambos controladores emulados el firmware indicó PM1A `0x604`, S5 `0/0`:
la prueba de registros host usa puertos `0x1804/0x1904` y tipos `5/6` para
verificar que la implementación no depende de esos valores de QEMU.

La prueba del botón también pasó sobre la imagen integrada final
`build/c600-fluid-2026-10-29/bleskernos-ata-c600-fluid1.img`, sin sustituir
kernel, Vision ni drivers. Se verificó SHA-256 de la imagen original intacto
`a9df7c43aca08e7c7e831c89bd7f91bad180fee4660d4bd8978e77a02dbe5d68`.
El menú capturado y el estado QMP `shutdown` quedan en
`build/c600-fluid-2026-10-29/poweroff/qemu-final-gui/`.

## Fuentes primarias consultadas

- [ACPI 6.5, modelo de tablas y FADT](https://uefi.org/specs/ACPI/6.5/05_ACPI_Software_Programming_Model.html).
- [ACPI 6.5, PM1 y transición S5](https://uefi.org/specs/ACPI/6.5/04_ACPI_Hardware_Specification.html).
- [Linux ACPICA, secuencia legacy SLP_TYP → SLP_EN](https://github.com/torvalds/linux/blob/master/drivers/acpi/acpica/hwsleep.c).
- [Linux ACPICA, preparación `_PTS`](https://github.com/torvalds/linux/blob/master/drivers/acpi/acpica/hwxfsleep.c).
- [FreeBSD ACPICA, transición legacy](https://github.com/freebsd/freebsd-src/blob/main/sys/contrib/dev/acpica/components/hardware/hwsleep.c).
- [Linux, validación y llamadas APM BIOS](https://github.com/torvalds/linux/blob/master/arch/x86/kernel/apm_32.c).

Se consultaron los formatos y el orden de operaciones. El lector y la integración
son originales de BlesKernOS; no se incorporó código fuente de esos proyectos.
