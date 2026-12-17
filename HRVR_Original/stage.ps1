param([switch]$HostOnly)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$dst=Join-Path $PSScriptRoot $(if($HostOnly){'build\host-test'}else{'Game'})
if ((Test-Path -LiteralPath $dst) -and ((Get-Item -LiteralPath $dst).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw 'The target must be a local VR directory.'
}
New-Item -ItemType Directory -Force -Path $dst,"$dst\hrvr_fx","$dst\data\scriptsbin64\gameplay\debug" | Out-Null
$setup="$PSScriptRoot\build\ReShade_Setup_6.8.0_Addon.exe"
if (!(Test-Path -LiteralPath $setup)) {
    Invoke-WebRequest -UseBasicParsing -Uri 'https://reshade.me/downloads/ReShade_Setup_6.8.0_Addon.exe' -OutFile $setup
}
if ((Get-FileHash -LiteralPath $setup).Hash -ne 'AFE4C8F13048306307983B8B3D41D5BF00A86820440B0E57DEA10950E1176445' -or
  (Get-AuthenticodeSignature -LiteralPath $setup).SignerCertificate.Thumbprint -ne '589690208A5E52FB96980C4A6698F50ACD47C49F') {throw 'Unexpected ReShade package'}
# ReShade setup is a signed self-extracting archive. Only its x64 component is needed.
if (!(Test-Path -LiteralPath "$dst\dxgi.dll")) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $bytes=[IO.File]::ReadAllBytes($setup)
    # Exact ZIP span for the pinned installer, excluding the PE header and signature.
    $mem=[IO.MemoryStream]::new($bytes,153088,4310459-153088,$false)
    $zip=[IO.Compression.ZipArchive]::new($mem,[IO.Compression.ZipArchiveMode]::Read)
    try { [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry('ReShade64.dll'),"$dst\dxgi.dll") }
    finally { $zip.Dispose(); $mem.Dispose() }
}
if ((Get-FileHash -LiteralPath "$dst\dxgi.dll").Hash -ne '0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7') {throw "Unexpected dxgi.dll in $dst"}
Copy-Item -LiteralPath "$PSScriptRoot\build\DimoboxVR.addon64","$root\HRMOD_port\pc\third_party\openxr\openxr_loader.dll" -Destination $dst
Copy-Item -LiteralPath "$root\hrvr_fx\HRVR_Stereo.fx" -Destination "$dst\hrvr_fx"
New-Item -ItemType Directory -Force -Path "$dst\assets\fonts" | Out-Null
foreach($font in 'hr_menu.fnt','hr_menu_0.a8','hr_menu_LICENSE.txt') {
    Copy-Item -LiteralPath "$root\HRMOD_port\app\src\main\assets\fonts\$font" -Destination "$dst\assets\fonts"
}
foreach($name in 'DimoboxVR.ini','ReShade.ini','VRonly.ini'){
    if($HostOnly -or !(Test-Path -LiteralPath "$dst\$name")) { Copy-Item -LiteralPath "$PSScriptRoot\src\$name" -Destination $dst }
}
if($HostOnly){
    Copy-Item -LiteralPath "$PSScriptRoot\build\host.exe" -Destination $dst
    return
}
foreach ($name in 'hr.x64.exe','atiags.dll','fmodex64.dll','fmod_event64.dll','fmod_event_net64.dll','steam_api64.dll'){
    Copy-Item -LiteralPath "$root\$name" -Destination $dst
    if((Get-FileHash -LiteralPath "$root\$name").Hash -ne (Get-FileHash -LiteralPath "$dst\$name").Hash){ throw "Mismatch $name" }
}
# Original packaged data stays on this drive. Never write through these links.
$maps='level11','level2','low3','low3b','low4','mid1','mid3','scripts','dlc0_hall_surv','dlc0_pad_surv','dlc1_boss_arena','dlc1_boss_arena_surv','dlc1_crusher','dlc1_factory','dlc1_factory_inside','dlc1_factory_inside_surv','dlc1_junkyard'
foreach($map in $maps){
    $name="pc_arch_$map.bin"
    if($map.StartsWith('dlc') -and !(Test-Path -LiteralPath "$root\$name")) {continue}
    if(!(Test-Path -LiteralPath "$dst\$name")){ New-Item -ItemType HardLink -Path "$dst\$name" -Target "$root\$name" | Out-Null }
}
foreach($name in 'fonts_unicode','localisation_unicode','textures','sound'){
    if(Test-Path -LiteralPath "$root\data\$name"){ Copy-Item -LiteralPath "$root\data\$name" -Destination "$dst\data" -Recurse -Force }
}
Copy-Item -LiteralPath "$PSScriptRoot\build\dimobox_xr.nut" -Destination "$dst\data\scriptsbin64\gameplay\debug"
Copy-Item -LiteralPath "$PSScriptRoot\build\DimoboxReduxVR.exe" -Destination $dst
Set-Content -LiteralPath "$dst\steam_appid.txt" -Value '407810' -Encoding ascii -NoNewline
Write-Output "Staged $dst"

