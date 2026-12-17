param([string]$Python='python.exe', [switch]$Offline)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$work=Join-Path $root 'build\hl2-import-tools'
$dest=Join-Path $root 'build\hl2-converter'
$venv=Join-Path $work 'venv'
$py=Join-Path $venv 'Scripts\python.exe'
$temp=Join-Path $work ('stage-'+[guid]::NewGuid().ToString('N'))
foreach($dir in @($work,$dest,$temp)){
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    if((Get-Item -LiteralPath $dir -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){
        throw "Unexpected reparse point $dir"
    }
}
$original=@($env:TEMP,$env:TMP,$env:PYINSTALLER_CONFIG_DIR)
try {
    $env:TMP=$env:TEMP=$temp
    $env:PYINSTALLER_CONFIG_DIR=Join-Path $work 'cache'
    if(!(Test-Path -LiteralPath $py)){
        & $Python -B -I -m venv $venv
        if($LASTEXITCODE){throw 'Creating the private Python environment failed'}
    }
    & $py -B -I -c "import sys; assert sys.platform=='win32' and sys.version_info[:2]==(3,12) and sys.maxsize>2**32"
    if($LASTEXITCODE){throw 'Use 64-bit Python 3.12 for Windows'}
    $index=@('--index-url','https://pypi.org/simple')
    if($Offline){$index=@('--no-index')}
    & $py -B -I -m pip --isolated install --disable-pip-version-check --no-cache-dir --only-binary=:all: @index -r "$PSScriptRoot\requirements.txt"
    if($LASTEXITCODE){throw 'Installing import tool dependencies failed'}
    # This offline converter uses neither networking nor NumPy test and random modules.
    $omit=@()
    foreach($name in 'ssl','_ssl','_hashlib','socket','_socket','_multiprocessing',
                     'multiprocessing','asyncio','numpy.random','numpy.fft',
                     'numpy._core._multiarray_tests','unittest','numpy.testing',
                     'pydoc','tkinter','pyexpat','xml','http','urllib.request',
                     'ctypes','_ctypes','_wmi') {
        $omit+='--exclude-module',$name
    }
    & $py -B -I -m PyInstaller --onedir --name converter --noupx --console --log-level WARN --specpath $temp --distpath "$temp\dist" --workpath "$temp\out" --paths $PSScriptRoot @omit "$PSScriptRoot\converter.py"
    if($LASTEXITCODE){throw 'Building converter.exe failed'}
    $package=Join-Path $temp 'dist\converter'
    $license=Join-Path $package 'notices'
    New-Item -ItemType Directory -Path $license | Out-Null
    $basePython=& $py -B -I -c 'import sys; print(sys.base_prefix)'
    $lib=Join-Path $venv 'Lib\site-packages'
    Copy-Item -LiteralPath "$basePython\LICENSE.txt" -Destination "$license\Python.txt"
    Copy-Item -LiteralPath "$lib\numpy-2.3.5.dist-info\LICENSE.txt" -Destination "$license\NumPy.txt"
    Copy-Item -LiteralPath "$lib\pyinstaller-6.16.0.dist-info\licenses\COPYING.txt" -Destination "$license\PyInstaller.txt"
    Copy-Item -LiteralPath "$lib\pyinstaller_hooks_contrib-2026.11.dist-info\licenses\LICENSE" -Destination "$license\PyInstaller-hooks.txt"
    if(Get-ChildItem -LiteralPath $dest -Recurse -Force | Where-Object {$_.Attributes -band [IO.FileAttributes]::ReparsePoint}){
        throw 'Unexpected link in the converter output directory'
    }
    foreach($existing in (Get-ChildItem -LiteralPath $dest -Recurse -File -Force)){
        if(!(Test-Path -LiteralPath ($package+$existing.FullName.Substring($dest.Length)))){
            throw 'Unexpected old file in build/hl2-converter. Use a fresh build directory.'
        }
    }
    foreach($item in (Get-ChildItem -LiteralPath $package -File -Recurse)){
        # Windows 10 and 11 supply these API sets and the Universal CRT.
        if($item.Name -like 'api-ms-win-*.dll' -or $item.Name -eq 'ucrtbase.dll'){continue}
        $target=$dest+$item.FullName.Substring($package.Length)
        New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
        Copy-Item -LiteralPath $item.FullName -Destination $target -Force
    }
    Write-Output "HL2 converter ready in $dest"
} finally {
    $env:TEMP,$env:TMP,$env:PYINSTALLER_CONFIG_DIR=$original
}
