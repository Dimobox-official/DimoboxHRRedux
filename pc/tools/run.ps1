param([string]$script, [string]$shots, [string]$args2 = "-window", [int]$timeout = 70)
# запуск автотеста ПК-сборки и конвертация снимков в png (в scratchpad)
$S = $PSScriptRoot   # скрипты и png — рядом с этим файлом
$B = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../build/Release'))
Set-Location $B
foreach ($n in $shots.Split(',')) { if ($n -and (Test-Path "$B\shots\$n.bmp")) { Remove-Item "$B\shots\$n.bmp" } }
$env:HR_SCRIPT = "$S\$script"
$p = Start-Process .\DimoboxHRRedux.exe -ArgumentList ($args2.Split(' ')) -PassThru
$p | Wait-Process -Timeout $timeout -ErrorAction SilentlyContinue
if (!$p.HasExited) { $p.Kill() }
foreach ($n in $shots.Split(',')) { if ($n -and (Test-Path "$B\shots\$n.bmp")) { & powershell -File ..\shot2png.ps1 "$B\shots\$n.bmp" "$S\$n.png" 800 } else { "нет снимка $n" } }
