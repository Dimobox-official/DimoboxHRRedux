# Create the source release from the project checkout or a previous source ZIP.
# No temporary checkout, game directory scan or network access is necessary.
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression
$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $PSScriptRoot 'dist'
$output = Join-Path $dist 'Dimobox-HR-Mods-0.5.1-Source.zip'
$files = [Collections.Generic.SortedDictionary[string,string]]::new([StringComparer]::OrdinalIgnoreCase)
$utf8 = [Text.UTF8Encoding]::new($false,$true)

function Assert-PlainPath([string]$Path) {
    $item = Get-Item -Force -LiteralPath $Path
    while ($null -ne $item -and $item.FullName -ne $root) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Cannot archive a link or junction: $($item.Name)"
        }
        if ($item -is [IO.DirectoryInfo]) { $item = $item.Parent } else { $item = $item.Directory }
    }
    if ($null -eq $item) { throw 'Path outside the project.' }
}

function Add-SourceFile([string]$Name,[string]$From = $Name) {
    if ($Name -notmatch '^(HRVR_Original|HRMOD_port|hrvr_fx)/' -or
        $Name -match '(^|/)\.|[:\\]|//|/(Game|ModsGame|dist|build|save|profiles|__pycache__)/') {
        throw "Unexpected source entry: $Name"
    }
    $path = Join-Path $root $From
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing source file: $From" }
    Assert-PlainPath $path
    $files.Add($Name,$path)
}

function Add-SourceFolder([string]$Folder,[string]$Pattern) {
    $path = Join-Path $root $Folder
    Assert-PlainPath $path
    foreach ($item in Get-ChildItem -LiteralPath $path -File) {
        if ($item.Name -cmatch $Pattern) { Add-SourceFile "$Folder/$($item.Name)" }
    }
}

function Add-PortableFile([string]$Name,[string]$Original) {
    if (Test-Path -LiteralPath (Join-Path $root $Name) -PathType Leaf) { Add-SourceFile $Name }
    else { Add-SourceFile $Name $Original }
}

# Deliberately use non-recursive source lists. No extracted game, build, key,
# user profile, converter output or screenshot directory enters this archive.
$mod = 'HRVR_Original'
foreach ($leaf in 'build.ps1','combine.ps1','stage.ps1','pack.ps1','pack-source.ps1',
                  'build-sandbox.mjs','import-props.mjs','MODS-RU.md','examples/TripleShot.nut',
                  'src/DimoboxVR.ini','src/Mods.ini','src/ReShade.ini','src/VRonly.ini',
                  'src/ReShade-LICENSE.txt','src/ms-include/cfloat','src/ms-include/cstdint','src/ms-include/cstddef') {
    Add-SourceFile "$mod/$leaf"
}
foreach ($leaf in 'pack-release.ps1','RELEASE-RU.md','import/import.mjs') {
    if (Test-Path -LiteralPath (Join-Path $PSScriptRoot $leaf) -PathType Leaf) { Add-SourceFile "$mod/$leaf" }
}
Add-SourceFile "$mod/BUILD-RU.md"
Add-SourceFile "$mod/import/hl2/README.md"
Add-SourceFile "$mod/import/hl2/build.ps1"
Add-SourceFile "$mod/import/hl2/requirements.txt"
Add-SourceFolder "$mod/import/hl2" '^[\w-]+\.py$'
Add-SourceFolder "$mod/src" '^[\w-]+\.(cpp|hpp|h|nut|cs)$'
Add-SourceFolder "$mod/tests" '^[\w-]+\.(cpp|hpp|h|nut)$'
Add-SourceFolder "$mod/sandbox" '^[\w-]+\.(cpp|h|inc)$'
Add-SourceFolder "$mod/sdk" '^reshade\w*\.hpp$'
Add-SourceFile 'hrvr_fx/HRVR_Stereo.fx'

$port = 'HRMOD_port'
$pc = "$port/pc"
$cpp = "$port/app/src/main/cpp"
$fonts = "$port/app/src/main/assets/fonts"
$release = "$port/release_beta42/DimoboxHRRedux_PC"
Add-PortableFile "$port/LICENSE" "$pc/build-clang/github/LICENSE"
Add-PortableFile "$port/THIRD-PARTY-NOTICES.md" "$pc/build-clang/github/THIRD-PARTY-NOTICES.md"
Add-SourceFolder $cpp '^[\w-]+\.(cpp|h|inc)$'
Add-SourceFolder "$cpp/third_party/squirrel" '^([\w-]+\.(cpp|h)|COPYRIGHT)$'
Add-SourceFile "$cpp/third_party/vgmstream-LICENSE.txt"
foreach ($leaf in 'hr_menu.fnt','hr_menu_0.a8','hr_menu_LICENSE.txt') { Add-SourceFile "$fonts/$leaf" }
Add-PortableFile "$fonts/OFL.txt" "$release/assets/fonts/OFL.txt"
foreach ($notice in 'COPYRIGHT','OpenXR-LICENSE.txt','OpenXR.txt','stb_image.h-LICENSE.txt',
                     'stb_vorbis.c-LICENSE.txt','vgmstream-LICENSE.txt') {
    Add-SourceFile "$release/notices/$notice"
}
foreach ($leaf in 'CMakeLists.txt','platform_win.cpp','video_pc.cpp','music_pc.cpp','vr_win.cpp',
                  'gl_funcs.inc','pack-viewmodels.mjs','third_party/stb/stb_image.h','third_party/stb/stb_vorbis.c',
                  'third_party/openxr/openxr_loader.dll','third_party/openxr/openxr_loader.lib') {
    Add-SourceFile "$pc/$leaf"
}
foreach ($folder in 'compat','compat/aaudio','compat/android','compat/EGL','compat/GLES2','compat/GLES3',
                     'compat/KHR','compat/khronos','compat/sys','third_party/openxr/include/openxr') {
    Add-SourceFolder "$pc/$folder" '^[\w-]+\.h$'
}
Add-SourceFolder "$pc/tools" '^(source_models|source_pack|import_construct|sandbox_mesh|create_sandbox)\.mjs$'

function Read-PublicSource([string]$Name) {
    $path = $files[$Name]
    if ($Name -eq "$fonts/hr_menu_0.a8" -or $Name -eq "$fonts/hr_menu.fnt" -or
        $Name -eq "$pc/third_party/openxr/openxr_loader.dll" -or $Name -eq "$pc/third_party/openxr/openxr_loader.lib") {
        return ,([IO.File]::ReadAllBytes($path))
    }
    $source = [IO.File]::ReadAllText($path,$utf8)
    if ($Name -eq "$mod/build.ps1" -or $Name -eq "$mod/build-sandbox.mjs") {
        # Use the compiler on PATH by default. -Compiler and CXX still work.
        $source = $source -replace "'[A-Za-z]:[\\/][^'""\r\n]*[\\/]clang\+\+\.exe'", "'clang++.exe'"
    }
    if ($Name -like '*.ps1') {
        $source = $source -replace "'[A-Za-z]:\\Windows\\(Microsoft\.NET\\[^']*\\csc\.exe)'", '"$env:WINDIR\$1"'
    }
    if ($Name -eq "$pc/CMakeLists.txt") {
        # The sandbox reuses this project's list of C++ translation units.
        # Its standalone build does not use the old application icon or cursor.
        $source = $source.Replace(' vr_win.cpp hrpc.rc)',' vr_win.cpp)')
    }
    if ($Name -eq "$port/THIRD-PARTY-NOTICES.md") {
        $source = $source -replace '(?m)^- \[Gradle Wrapper\].*\r?\n',''
        $source = $source.Replace('separately downloaded','bundled')
    }
    if ($source.Contains([char]0) -or
        $source -match '(?i)[a-z]:[\\/]+(?:Users|SteamLibrary|Documents and Settings)[\\/]|/home/[\w.-]+/|/Users/[\w.-]+/' -or
        $source -match 'gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{20,}|-----BEGIN (?:\w+ )*PRIVATE KEY-----|sk-[A-Za-z0-9_-]{32,}') {
        throw "Review unexpected binary, private path or credential in $Name"
    }
    return ,($utf8.GetBytes($source))
}

foreach ($required in "$mod/src/Setup.cs","$mod/src/addon.cpp","$mod/src/dimobox_xr.nut",
                        "$mod/sdk/reshade.hpp","$mod/sandbox/main.cpp","$mod/sandbox/bindings.inc",
                        "$mod/import/hl2/converter.py","$mod/import/hl2/convert.py","$mod/import/hl2/vpk.py",
                        "$mod/import/hl2/sounds.py","$mod/import/hl2/skeleton.py",
                        "$cpp/third_party/squirrel/COPYRIGHT","$pc/tools/source_models.mjs","$pc/tools/source_pack.mjs") {
    if (!$files.ContainsKey($required)) { throw "Incomplete sources: $required" }
}
if (!(Test-Path -LiteralPath $dist)) { New-Item -ItemType Directory -Path $dist | Out-Null }
Assert-PlainPath $dist
if (Test-Path -LiteralPath $output) { Assert-PlainPath $output }
$temp = Join-Path $dist ([IO.Path]::GetRandomFileName())
$hashes = @{}
$sha = [Security.Cryptography.SHA256]::Create()
try {
    $file = [IO.File]::Open($temp,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try {
        $zip = [IO.Compression.ZipArchive]::new($file,[IO.Compression.ZipArchiveMode]::Create,$true)
        try {
            foreach ($name in $files.Keys) {
                $bytes = Read-PublicSource $name
                $hashes.Add($name,[Convert]::ToBase64String($sha.ComputeHash($bytes)))
                $entry = $zip.CreateEntry($name,[IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = [DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
                $stream = $entry.Open()
                try { $stream.Write($bytes,0,$bytes.Length) } finally { $stream.Dispose() }
            }
        } finally { $zip.Dispose() }
    } finally { $file.Dispose() }
    $file = [IO.File]::OpenRead($temp)
    try {
        $zip = [IO.Compression.ZipArchive]::new($file,[IO.Compression.ZipArchiveMode]::Read,$true)
        try {
            foreach ($entry in $zip.Entries) {
                $stream = $entry.Open()
                try { $actual = [Convert]::ToBase64String($sha.ComputeHash($stream)) } finally { $stream.Dispose() }
                if ($actual -cne $hashes[$entry.FullName]) { throw "Corrupt or duplicate ZIP entry: $($entry.FullName)" }
                $hashes.Remove($entry.FullName)
            }
            if ($hashes.Count) { throw 'Missing source files in ZIP.' }
        } finally { $zip.Dispose() }
    } finally { $file.Dispose() }
    if ([IO.File]::Exists($output)) {
        $backup = Join-Path $dist ([IO.Path]::GetRandomFileName())
        [IO.File]::Replace($temp,$output,$backup)
        [IO.File]::Delete($backup)
    } else {
        [IO.File]::Move($temp,$output)
    }
    Write-Output "Verified $($files.Count) source entries in $output"
    Get-FileHash -LiteralPath $output -Algorithm SHA256
} finally {
    $sha.Dispose()
    if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
}
