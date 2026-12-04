[CmdletBinding()]
param([string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $PSScriptRoot '../../build/bfs4-reader-windows' }
$compiler = Join-Path $env:WINDIR 'Microsoft.NET/Framework/v4.0.30319/csc.exe'
if (-not (Test-Path -LiteralPath $compiler)) { throw 'Se requiere .NET Framework 4.x de Windows.' }
$null = New-Item -ItemType Directory -Force -Path $OutputDirectory
$output = (Resolve-Path -LiteralPath $OutputDirectory).ProviderPath
$sources = @('Core.cs', 'Devices.cs', 'MainForm.cs', 'Program.cs') | ForEach-Object { Join-Path $PSScriptRoot $_ }
& $compiler /nologo /target:winexe /platform:anycpu /optimize+ /utf8output "/out:$output/BlesKernOS-BFS4-Reader.exe" /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /reference:System.Management.dll @sources
if ($LASTEXITCODE -ne 0) { throw "La compilación falló: $LASTEXITCODE" }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'LEEME.txt') -Destination $output
Write-Host (Join-Path $output 'BlesKernOS-BFS4-Reader.exe')
