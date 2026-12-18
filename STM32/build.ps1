param([string]$Keil='D:\Keil5\UV4\UV4.exe')
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $Keil)) { throw 'Set -Keil to your UV4.exe path' }
$projectFile = Join-Path $PSScriptRoot 'Projects\MDK-ARM\STM32H743.uvprojx'
$buildLog = Join-Path $PSScriptRoot 'build.log'
$process = Start-Process -FilePath $Keil -ArgumentList @('-r', ('"' + $projectFile + '"'), '-t', 'CoaxCable_HMI_Link', '-j0', '-o', ('"' + $buildLog + '"')) -Wait -PassThru -WindowStyle Hidden
if (-not (Test-Path -LiteralPath $buildLog)) { throw 'Keil did not produce build.log' }
$result = Get-Content -LiteralPath $buildLog -Raw
Write-Output $result
if ($process.ExitCode -ne 0 -or $result -notmatch '0 Error\(s\), 0 Warning\(s\)' -or
    $result -match '(?im)^\s*Error:') { throw 'Build failed or produced warnings; inspect build.log' }
