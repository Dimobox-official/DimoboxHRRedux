param([switch]$Mods,[switch]$Portable)
$ErrorActionPreference = 'Stop'
if($Portable){ $Mods=$true }
$compiler = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$dist = Join-Path $PSScriptRoot 'dist'
if ($Mods) { $dist = Join-Path $dist 'mods' }
if (!(Test-Path -LiteralPath $dist)) {
    New-Item -ItemType Directory -Path $dist | Out-Null
}
if ((Get-Item -Force -LiteralPath $dist).Attributes -band [IO.FileAttributes]::ReparsePoint) {
    throw 'dist must be a local directory.'
}

# Only the portable package includes the redistributable runtime and local converters.
$resources = @(
    'build\DimoboxReduxVR.exe'
    'build\DimoboxVR.addon64'
    'src\DimoboxVR.ini'
    'src\ReShade.ini'
    'src\VRonly.ini'
    'build\dimobox_xr.nut'
    '..\hrvr_fx\HRVR_Stereo.fx'
    '..\HRMOD_port\pc\third_party\openxr\openxr_loader.dll'
    '..\HRMOD_port\release_beta42\DimoboxHRRedux_PC\notices\OpenXR.txt'
    '..\HRMOD_port\release_beta42\DimoboxHRRedux_PC\notices\OpenXR-LICENSE.txt'
    'src\ReShade-LICENSE.txt'
    '..\HRMOD_port\app\src\main\assets\fonts\hr_menu.fnt'
    '..\HRMOD_port\app\src\main\assets\fonts\hr_menu_0.a8'
    '..\HRMOD_port\app\src\main\assets\fonts\hr_menu_LICENSE.txt'
)
$options = @('/nologo','/target:winexe','/platform:x64','/optimize+','/codepage:65001',
             '/reference:System.IO.Compression.dll','/reference:System.Windows.Forms.dll')
if ($Mods) {
    $options += '/define:MOD_LOADER'
    $resources += 'build\Dimobox-Sandbox.exe','src\Mods.ini'
}
if ($Portable) {
    $runtime=Join-Path $PSScriptRoot 'build/host-test/dxgi.dll'
    if ((Get-FileHash $runtime).Hash -ne '0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7') { throw 'ReShade runtime integrity check failed' }
    $resources += 'build\LocalImport.zip','build\host-test\dxgi.dll'
}
foreach ($resource in $resources) {
    $item = Get-Item -LiteralPath (Join-Path $PSScriptRoot $resource) -Force
    if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected a regular file for $resource"
    }
    $options += "/resource:$($item.FullName),$($item.Name)"
}

function Install-PackageFile([string]$Source, [string]$Name) {
    $path = Join-Path $dist $Name
    if (Test-Path -LiteralPath $path) {
        $item = Get-Item -LiteralPath $path -Force
        if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Refusing to replace $path"
        }
        $backup = Join-Path $dist ([IO.Path]::GetRandomFileName())
        [IO.File]::Replace($Source, $path, $backup)
        [IO.File]::Delete($backup)
    } else {
        [IO.File]::Move($Source, $path)
    }
}

$temp = Join-Path $dist ([guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temp | Out-Null
$exe = Join-Path $temp 'Dimobox-HR-VR.exe'
$bat = Join-Path $temp 'Start-HR-VR.bat'
$demo = Join-Path $temp 'Preview-HR-VR-Hands.bat'
if ($Mods) { $exe = Join-Path $temp 'Dimobox-HR-Mods.exe' }
try {
    $sources=@((Join-Path $PSScriptRoot 'src\Setup.cs'))
    if ($Mods){$sources += (Join-Path $PSScriptRoot 'src\Import.cs')}
    & $compiler @options "/out:$exe" @sources
    if ($LASTEXITCODE) { throw "C# compilation failed ($LASTEXITCODE)" }
    if ($Mods) {
        $lines = @('@echo off','setlocal','"%~dp0Dimobox-HR-Mods.exe" --vr','exit /b %errorlevel%')
        [IO.File]::WriteAllLines($bat, [string[]]$lines, [Text.Encoding]::ASCII)
        Install-PackageFile $exe 'Dimobox-HR-Mods.exe'
        Install-PackageFile $bat 'Start-HR-Mods-VR.bat'
        $scripts=Join-Path $dist 'DimoboxMods'
        New-Item -ItemType Directory -Force $scripts | Out-Null
        if((Get-Item -LiteralPath $scripts -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Scripts directory is a link'}
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'examples\TripleShot.nut') -Destination $scripts
        Write-Output "Packaged mods EXE and VR BAT in $dist"
        return
    }
    $lines = @('@echo off','setlocal','"%~dp0Dimobox-HR-VR.exe" %*','exit /b %errorlevel%')
    [IO.File]::WriteAllLines($bat, [string[]]$lines, [Text.Encoding]::ASCII)
    $lines[2] = '"%~dp0Dimobox-HR-VR.exe" --hands'
    [IO.File]::WriteAllLines($demo, [string[]]$lines, [Text.Encoding]::ASCII)
    Install-PackageFile $exe 'Dimobox-HR-VR.exe'
    Install-PackageFile $bat 'Start-HR-VR.bat'
    Install-PackageFile $demo 'Preview-HR-VR-Hands.bat'
    Write-Output "Packaged EXE, VR and preview BATs in $dist"
} finally {
    [IO.File]::Delete($exe)
    [IO.File]::Delete($bat)
    [IO.File]::Delete($demo)
    [IO.Directory]::Delete($temp)
}
