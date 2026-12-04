<# Native Windows integration: run from PowerShell with -ExecutionPolicy Bypass.
   Pass a disk with RAMTEST startup and -CompletionMarker '[RAMTEST] DONE result=PASS'
   to exercise memory, graphics contexts, applications and depth changes too. #>
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Image,
    [string]$Out,
    [string]$Qemu,
    [int[]]$CPUs = @(1,2,4),
    [ValidateSet('vmware','std','virtio','cirrus')][string]$Video = 'vmware',
    [ValidateSet('ide','ahci')][string]$Storage = 'ide',
    [ValidateRange(32,4096)][int]$MemoryMB = 256,
    [string]$CompletionMarker = '[BKBOOT] DESKTOP RELEASED',
    [int]$TimeoutSeconds = 180
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$launcher=Join-Path $root 'tools/run_windows.ps1'
if(-not $Out){$Out=Join-Path $root 'build/whpx-validation'}
$outPath=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
New-Item -ItemType Directory -Path $outPath -Force | Out-Null
$imagePath=(Resolve-Path -LiteralPath $Image).ProviderPath
$results=@()
foreach($count in $CPUs){
    $listener=New-Object System.Net.Sockets.TcpListener([System.Net.IPAddress]::Loopback,0)
    $listener.Start();$port=$listener.LocalEndpoint.Port;$listener.Stop()
    $prefix=Join-Path $outPath "whpx-$Video-$Storage-$MemoryMB-$count"
    $serial="$prefix-serial.log"
    if(Test-Path -LiteralPath $serial){Remove-Item -LiteralPath $serial}
    $job=Start-Job -ScriptBlock {
        param($script,$disk,$cores,$video,$log,$qmp,$qemuExe,$storage,$memory)
        & $script -Image $disk -CPUs $cores -Video $video -SerialLog $log -QmpPort $qmp -Headless -Qemu $qemuExe -Storage $storage -MemoryMB $memory
    } -ArgumentList $launcher,$imagePath,$count,$Video,$serial,$port,$Qemu,$Storage,$MemoryMB
    $client=$null;$reader=$null;$writer=$null
    $clock=[System.Diagnostics.Stopwatch]::StartNew()
    try{
        $complete=$false
        while($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds){
            $log=''
            if(Test-Path -LiteralPath $serial){
                $logStream=[IO.File]::Open($serial,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite)
                $logReader=New-Object System.IO.StreamReader($logStream)
                try{$log=$logReader.ReadToEnd()}finally{$logReader.Dispose()}
            }
            if($log -match '\[PANIC\]|PAGE FAULT|excepcion Ring 3'){throw "Guest fault: $serial"}
            if($log.Contains($CompletionMarker)){$complete=$true;break}
            if($job.State -ne 'Running'){
                Receive-Job $job
                throw "QEMU terminated before completion: $serial"
            }
            Start-Sleep -Milliseconds 200
        }
        if(-not $complete){throw "Timeout waiting for $CompletionMarker : $serial"}
        if($count -gt 1 -and -not $log.Contains("$count/$count CPU(s) online")){
            throw "Not all $count CPUs came online"
        }
        $client=New-Object System.Net.Sockets.TcpClient('127.0.0.1',$port)
        $stream=$client.GetStream();$stream.ReadTimeout=10000
        $reader=New-Object System.IO.StreamReader($stream)
        $writer=New-Object System.IO.StreamWriter($stream);$writer.AutoFlush=$true
        $null=$reader.ReadLine()
        function Send-Qmp($command,$arguments=@{}){
            $writer.WriteLine((@{execute=$command;arguments=$arguments}|ConvertTo-Json -Depth 5 -Compress))
            do{
                $line=$reader.ReadLine()
                if(-not $line){throw 'QMP closed'}
                $reply=$line|ConvertFrom-Json
                if($reply.PSObject.Properties.Name -contains 'error'){throw $line}
            }while($reply.PSObject.Properties.Name -notcontains 'return')
            return $reply.return
        }
        $null=Send-Qmp 'qmp_capabilities'
        $status=Send-Qmp 'query-status'
        if(-not $status.running){throw 'VM is not running'}
        $null=Send-Qmp 'screendump' @{filename="$prefix.ppm"}
        $registers=Send-Qmp 'human-monitor-command' @{ 'command-line'='info registers' }
        [IO.File]::WriteAllText("$prefix-registers.txt",$registers)
        $null=Send-Qmp 'quit'
        $null=Wait-Job $job -Timeout 10
        $results+=@{cpus=$count;video=$Video;storage=$Storage;memory_mb=$MemoryMB;passed=$true;elapsed_seconds=$clock.Elapsed.TotalSeconds;serial=$serial}
        Write-Output "PASS WHPX $count CPU(s), $Video, $CompletionMarker"
    } finally {
        # Only retire a QEMU belonging to this test's unique loopback QMP port.
        $owned=Get-CimInstance Win32_Process -Filter "Name='qemu-system-i386.exe' OR Name='qemu-system-x86_64.exe'" |
            Where-Object { $_.CommandLine -like "*tcp:127.0.0.1:$port,server=on,wait=off*" }
        foreach($process in $owned){Stop-Process -Id $process.ProcessId -ErrorAction SilentlyContinue}
        if($client){$client.Dispose()}
        Receive-Job $job -ErrorAction Continue | Out-File "$prefix-qemu.log"
        Stop-Job $job -ErrorAction SilentlyContinue
        Remove-Job $job -Force -ErrorAction SilentlyContinue
    }
}
$results|ConvertTo-Json -Depth 5|Set-Content -Encoding UTF8 (Join-Path $outPath 'result.json')
