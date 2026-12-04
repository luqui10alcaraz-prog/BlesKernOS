<#
.SYNOPSIS
Run BlesKernOS with native QEMU/WHPX on Windows.
.EXAMPLE
.\tools\run_windows.ps1
.EXAMPLE
.\tools\run_windows.ps1 -Image .\build\optimization-2026-10-28\bleskernos-ata-optimization.img -CPUs 4
.NOTES
Snapshot mode is the default. Use -Persistent to keep guest disk writes.
WHPX remains enabled; kernel-irqchip=off selects QEMU's emulated interrupt
controller for the guest's legacy PIC/PIT, not software CPU emulation.
#>
[CmdletBinding()]
param(
    [string]$Image,
    [string]$Qemu,
    [ValidateRange(1,16)][int]$CPUs = 2,
    [ValidateRange(32,4096)][int]$MemoryMB = 256,
    [ValidateSet('vmware','std','virtio','cirrus','virtio-gl')][string]$Video = 'vmware',
    [ValidateSet('ide','ahci')][string]$Storage = 'ide',
    [switch]$Persistent,
    [switch]$Headless,
    [string]$SerialLog,
    [ValidateRange(0,65535)][int]$QmpPort = 0,
    [switch]$ArgumentsOnly
)

$ErrorActionPreference = 'Stop'
if ($env:OS -ne 'Windows_NT') { throw 'Este lanzador requiere QEMU nativo para Windows.' }
if (-not $Image) { $Image = Join-Path $PSScriptRoot '../build/bleskernos-ata-user.img' }
$imagePath = (Resolve-Path -LiteralPath $Image).ProviderPath
if (-not (Test-Path -LiteralPath $imagePath -PathType Leaf)) { throw "No es una imagen: $Image" }

if (-not $Qemu) {
    $command = Get-Command qemu-system-i386.exe -CommandType Application -ErrorAction SilentlyContinue
    if ($command) { $Qemu = $command.Source }
    else { $Qemu = Join-Path $env:ProgramFiles 'qemu/qemu-system-i386.exe' }
}
$qemuPath = (Resolve-Path -LiteralPath $Qemu).ProviderPath

$qemuArgs = @(
    '-accel', 'whpx',
    '-machine', 'pc,kernel-irqchip=off',
    '-cpu', 'Westmere',
    '-smp', "$CPUs,sockets=1,cores=$CPUs,threads=1",
    '-m', "$MemoryMB",
    '-boot', 'c',
    '-no-reboot', '-no-shutdown'
)
if ($Video -eq 'virtio-gl') {
    if ($Headless) { throw 'virtio-gl requiere SDL/OpenGL; use virtio para pruebas headless.' }
    $qemuArgs += @('-vga', 'none', '-device', 'virtio-vga-gl', '-display', 'sdl,gl=on')
} else {
    $qemuArgs += @('-vga', $Video)
}
$diskPath = $imagePath.Replace(',', ',,')
if ($Storage -eq 'ahci') {
    $qemuArgs += @('-device', 'ich9-ahci,id=ahci',
        '-drive', ('file=' + $diskPath + ',format=raw,if=none,id=os'),
        '-device', 'ide-hd,drive=os,bus=ahci.0')
} else {
    $qemuArgs += @('-drive', ('file=' + $diskPath + ',format=raw,if=ide,index=0'))
}
if (-not $Persistent) { $qemuArgs += '-snapshot' }
if ($Headless) { $qemuArgs += @('-display', 'none') }
if ($SerialLog) {
    $logPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($SerialLog)
    $logParent = Split-Path -Parent $logPath
    if (-not (Test-Path -LiteralPath $logParent)) {
        New-Item -ItemType Directory -Path $logParent -Force | Out-Null
    }
    $qemuArgs += @('-serial', ('file:' + $logPath))
} else { $qemuArgs += @('-serial', 'stdio') }
if ($QmpPort) { $qemuArgs += @('-qmp', "tcp:127.0.0.1:$QmpPort,server=on,wait=off") }

if ($ArgumentsOnly) {
    [pscustomobject]@{ Executable = $qemuPath; Arguments = [string[]]$qemuArgs }
    return
}

$accelerators = & $qemuPath -accel help 2>&1
if ($LASTEXITCODE -ne 0 -or -not ($accelerators -match '^whpx\s*$')) {
    throw 'Este QEMU no ofrece WHPX. Instalá una compilación nativa con Windows Hypervisor Platform.'
}
Write-Host "BlesKernOS: WHPX, $CPUs CPU(s), $MemoryMB MiB, video $Video, storage $Storage"
Write-Host 'Interrupciones PIC/PIT mediante QEMU; aceleracion de CPU WHPX activa.'
& $qemuPath @qemuArgs
if ($LASTEXITCODE -ne 0) { throw "QEMU termino con codigo $LASTEXITCODE. Revisá su mensaje anterior." }
