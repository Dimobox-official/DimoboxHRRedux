# Windows x64, PowerShell 7. Build the runtime ZIP without any installed games.
param([string]$Python='python.exe',[switch]$RebuildConverter)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression.FileSystem
Push-Location $PSScriptRoot
try {
    $node='node-v24.22.3-win-x64'
    $hash='e612af99f626ab415ea225af6bce5c971feb448cb5cae250bb1c3fa50c5f7d9f'
    $zipPath=Join-Path $PWD "build/$node.zip"
    $converter=Join-Path $PWD 'build/hl2-converter'
    if($RebuildConverter -or !(Test-Path -LiteralPath "$converter/converter.exe")){
        & ./import/hl2/build.ps1 -Python $Python
    }
    if(!(Test-Path -LiteralPath $zipPath)){
        Invoke-WebRequest "https://nodejs.org/dist/v24.22.3/$node.zip" -OutFile $zipPath -TimeoutSec 180
    }
    if((Get-FileHash $zipPath).Hash -ne $hash){throw 'Node archive hash mismatch'}
    $nodeArchive=[IO.Compression.ZipFile]::OpenRead($zipPath)
    try{
        foreach($leaf in 'node.exe','LICENSE'){
            $entry=$nodeArchive.GetEntry("$node/$leaf")
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,(Join-Path $PWD "build/node-$leaf"),$true)
        }
    }finally{$nodeArchive.Dispose()}
    function Write-ReleaseArchive([string]$Path,[System.Collections.IDictionary]$Files){
        $dest=[IO.Path]::GetFullPath((Join-Path $PWD $Path))
        $tmp="$dest.$([Guid]::NewGuid().ToString('N')).tmp"
        $zip=[IO.Compression.ZipFile]::Open($tmp,[IO.Compression.ZipArchiveMode]::Create)
        try{
            foreach($key in $Files.Keys){
                $item=Get-Item -LiteralPath $Files[$key] -Force
                if($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
                   $key -match '(^/|\\|\.\.|:|\.bin$|\.vpk$|\.hvm$|\.hva$|\.wav$|\.pfx$|\.key$)'){
                    throw "Not a release file $key"
                }
                $level=if($key -eq 'Dimobox-HR-Mods.exe'){[IO.Compression.CompressionLevel]::Fastest}else{[IO.Compression.CompressionLevel]::Optimal}
                $null=[IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$item.FullName,[string]$key,$level)
            }
        }finally{$zip.Dispose()}
        $check=[IO.Compression.ZipFile]::OpenRead($tmp)
        try{
            if($check.Entries.Count -ne $Files.Count){throw 'Unexpected ZIP entry count'}
            foreach($e in $check.Entries){
                $stream=$e.Open()
                try{
                    if((Get-FileHash -InputStream $stream).Hash -ne (Get-FileHash -LiteralPath $Files[$e.FullName]).Hash){
                        throw "ZIP mismatch $($e.FullName)"
                    }
                }finally{$stream.Dispose()}
            }
        }finally{$check.Dispose()}
        [IO.File]::Move($tmp,$dest,$true)
        Write-Output "$Path  $($Files.Count) entries"
    }
    $import=[ordered]@{
        'node.exe'='build/node-node.exe'
        'HRVR_Original/import-props.mjs'='import-props.mjs'
        'HRMOD_port/pc/pack-viewmodels.mjs'='../HRMOD_port/pc/pack-viewmodels.mjs'
    }
    foreach($name in 'source_models','import_construct','source_pack','sandbox_mesh'){
        $import["HRMOD_port/pc/tools/$name.mjs"]="../HRMOD_port/pc/tools/$name.mjs"
    }
    foreach($f in Get-ChildItem -LiteralPath $converter -File -Recurse -Force){
        $key=[IO.Path]::GetRelativePath($converter,$f.FullName).Replace('\','/')
        if($key -notmatch '^(converter\.exe|_internal/.+|notices/[^/]+\.txt)$'){throw "Unexpected converter file $key"}
        $import["hl2/$key"]=$f.FullName
    }
    Write-ReleaseArchive 'build/LocalImport.zip' $import
    & ./pack.ps1 -Portable
    $notices='../HRMOD_port/release_beta42/DimoboxHRRedux_PC/notices'
    $files=[ordered]@{
        'Dimobox-HR-Mods.exe'='dist/mods/Dimobox-HR-Mods.exe'
        'Start-HR-Mods-VR.bat'='dist/mods/Start-HR-Mods-VR.bat'
        'DimoboxMods/TripleShot.nut'='examples/TripleShot.nut'
        'MODS-RU.md'='MODS-RU.md'
        'HRVR_Original/notices/ReShade.txt'='src/ReShade-LICENSE.txt'
        'HRVR_Original/notices/Node.txt'='build/node-LICENSE'
        'HRVR_Original/notices/hr_menu_LICENSE.txt'='../HRMOD_port/app/src/main/assets/fonts/hr_menu_LICENSE.txt'
    }
    foreach($leaf in 'COPYRIGHT','OpenXR-LICENSE.txt','OpenXR.txt','vgmstream-LICENSE.txt','stb_image.h-LICENSE.txt','stb_vorbis.c-LICENSE.txt'){
        $files["HRVR_Original/notices/$leaf"]="$notices/$leaf"
    }
    foreach($license in Get-ChildItem -LiteralPath "$converter/notices" -File -Filter '*.txt'){
        $files["HRVR_Original/notices/$($license.Name)"]=$license.FullName
    }
    $files['HRVR_Original/notices/OFL.txt']=if(Test-Path '../HRMOD_port/app/src/main/assets/fonts/OFL.txt'){
        '../HRMOD_port/app/src/main/assets/fonts/OFL.txt'
    }else{"$notices/../assets/fonts/OFL.txt"}
    $files['HRVR_Original/notices/Dimobox-Engine.txt']=if(Test-Path '../HRMOD_port/LICENSE'){
        '../HRMOD_port/LICENSE'
    }else{'../HRMOD_port/pc/build-clang/github/LICENSE'}
    Write-ReleaseArchive 'dist/Dimobox-HR-Mods-0.5.1-Windows-x64.zip' $files
}finally{Pop-Location}
