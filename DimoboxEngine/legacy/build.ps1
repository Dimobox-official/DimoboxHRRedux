param([string]$Compiler="C:\Program Files\Windhawk\Compiler\bin\clang++.exe")
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'DimoboxLegacy.exe'
& $Compiler '--target=i686-w64-windows-gnu' '-std=c++14' '-Os' '-march=i686' '-mno-sse' '-mno-sse2' '-mno-mmx' '-fno-exceptions' '-fno-rtti' '-fno-stack-protector' '-fno-builtin' '-nostdlib' '-mwindows' '-Wl,--entry,_start,--subsystem,windows:5.01,--major-os-version,5,--minor-os-version,1,--strip-all' (Join-Path $PSScriptRoot 'player.cpp') '-ld3d8' '-luser32' '-lkernel32' '-o' $exe
if ($LASTEXITCODE) {throw "Clang exited with $LASTEXITCODE"}

# Verify the actual PE import descriptors without external SDK utilities.
$image=[IO.File]::ReadAllBytes($exe)
function ReadLegacyWord([int]$index) { [BitConverter]::ToUInt16($image,$index) }
function ReadLegacyDword([int]$index) { [BitConverter]::ToUInt32($image,$index) }
$pe=ReadLegacyDword 60
$opt=$pe+24
if ((ReadLegacyDword $pe) -ne 0x4550 -or (ReadLegacyWord ($pe+4)) -ne 0x14c -or
    (ReadLegacyWord $opt) -ne 0x10b -or (ReadLegacyWord ($opt+68)) -ne 2 -or
    (ReadLegacyDword ($opt+40)) -ne 0x10005 -or (ReadLegacyDword ($opt+48)) -ne 0x10005) {
    throw 'Unexpected PE machine, format or target version'
}
$sections=$opt+(ReadLegacyWord ($pe+20))
$count=ReadLegacyWord ($pe+6)
function GetLegacyOffset([int]$rva) {
    for ($i=0;$i -lt $count;$i++) {
        $section=$sections+40*$i
        $rel=$rva-(ReadLegacyDword ($section+12))
        if ($rel -ge 0 -and $rel -lt (ReadLegacyDword ($section+16))) {
            return (ReadLegacyDword ($section+20))+$rel
        }
    }
    throw 'Invalid PE offset'
}
$descriptor=GetLegacyOffset (ReadLegacyDword ($opt+104))
$imports=@()
while ($name=ReadLegacyDword ($descriptor+12)) {
    $start=GetLegacyOffset $name
    $end=[Array]::IndexOf($image,[byte]0,$start)
    $imports+=[Text.Encoding]::ASCII.GetString($image,$start,$end-$start).ToLowerInvariant()
    $descriptor+=20
}
if ((($imports | Sort-Object) -join ',') -ne 'd3d8.dll,kernel32.dll,user32.dll') {
    throw "Unexpected imports $imports"
}
Write-Output "PE32 x86 GUI 5.01  $imports"
