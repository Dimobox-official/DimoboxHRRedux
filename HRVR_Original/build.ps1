param([switch]$Tests,[switch]$HostTest,[string]$Compiler='clang++.exe')
$ErrorActionPreference='Stop'
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force build | Out-Null
    & ./combine.ps1
    $xr='../HRMOD_port/pc/third_party/openxr'
    $game='../HRMOD_port/app/src/main/cpp'
    $ccflags=@('--target=x86_64-w64-windows-gnu','-std=c++17','-DNOMINMAX','-fms-extensions','-Wno-ignored-attributes','-O2','-static',"-I$xr/include","-I$game",'-Isdk','-Isrc')
    $libs=@('-ld3d11','-ld3dcompiler_47','-ldxgi','-ldxguid','-luser32','-lgdi32','-lwinmm')
    function Invoke-Compile {
        & $Compiler @ccflags @args
        if($LASTEXITCODE){throw "Compilation failed $args"}
    }
    & $Compiler --target=x86_64-pc-windows-msvc -fms-extensions -ffreestanding -fno-exceptions -fno-rtti -O2 -std=c++17 -Isdk -Isrc/ms-include -c src/reshade_ms.cpp -o build/reshade_ms.o
    if($LASTEXITCODE){throw 'ReShade MS ABI adapter failed'}
    $objects=@('build/reshade_ms.o')
    $hands=@('build/gloves.o','build/port_wheel.o','build/hero.o','build/katana.o','build/firearms.o','build/wrist_hud.o','build/hl2_models.o')
    $compat=@('-D_USE_MATH_DEFINES','-I../HRMOD_port/pc/compat','-I../HRMOD_port/pc')
    foreach($name in 'anim','hkt','archive','hero_data'){
        $folder=if($name -eq 'hero_data'){'src'}else{$game}
        Invoke-Compile @compat -c "$folder/$name.cpp" -o "build/$name.o"
        $hands+="build/$name.o"
        $objects+="build/$name.o"
    }
    foreach($name in 'actions','controls','headset','stereo','gloves','port_wheel','hero','katana','firearms','wrist_hud','hl2_models','mod_menu','addon'){
        Invoke-Compile -c "src/$name.cpp" -o "build/$name.o"
        $objects+="build/$name.o"
    }
    Invoke-Compile -shared @objects "$xr/openxr_loader.lib" @libs -o build/DimoboxVR.addon64
    Invoke-Compile -mwindows -municode src/launcher.cpp "$xr/openxr_loader.lib" -luser32 -o build/DimoboxReduxVR.exe
    if($Tests){
        Invoke-Compile tests/tracking_test.cpp -o build/tracking_test.exe
        Invoke-Compile tests/stereo_test.cpp build/stereo.o @libs -o build/stereo_test.exe
        Invoke-Compile tests/session_test.cpp build/headset.o build/actions.o build/stereo.o @hands @libs -o build/session_test.exe
        Invoke-Compile tests/gloves_test.cpp @hands @libs -o build/gloves_test.exe
        Invoke-Compile tests/katana_test.cpp @hands @libs -o build/katana_test.exe
        Invoke-Compile tests/firearms_test.cpp @hands @libs -o build/firearms_test.exe
        Invoke-Compile tests/wrist_hud_test.cpp @hands @libs -o build/wrist_hud_test.exe
        Invoke-Compile tests/mod_menu_test.cpp build/mod_menu.o @libs -o build/mod_menu_test.exe
        Invoke-Compile tests/hl2_models_test.cpp @hands @libs -o build/hl2_models_test.exe
        Invoke-Compile tests/arsenal_wheel_test.cpp @hands @libs -o build/arsenal_wheel_test.exe
        Invoke-Compile tests/hl2_pose_test.cpp @libs -o build/hl2_pose_test.exe
        Invoke-Compile tests/motion_test.cpp @libs -o build/motion_test.exe
        $sq="$game/third_party/squirrel"
        $inputs=(Get-ChildItem -LiteralPath $sq -Filter '*.cpp').FullName
        Invoke-Compile -w "-I$sq" tests/xr_script_test.cpp @inputs -o build/xr_script_test.exe
        foreach($test in 'tracking','stereo','gloves','katana','firearms','wrist_hud','hl2_models','hl2_pose','mod_menu','arsenal_wheel','motion','session','xr_script'){
            if($test -eq 'gloves'){ & ./build/gloves_test.exe --bmp }
            elseif($test -eq 'katana'){ & ./build/katana_test.exe build/katana.bmp }
            elseif($test -eq 'firearms'){ & ./build/firearms_test.exe build/cln.bmp build/nrg.bmp }
            elseif($test -eq 'mod_menu'){ & ./build/mod_menu_test.exe build/mods-entry.bmp build/mods-main.bmp build/mods-scripts.bmp build/mods-vr.bmp }
            elseif($test -eq 'hl2_models'){ & ./build/hl2_models_test.exe build/hl2.bmp build/hl2-vr.bmp }
            elseif($test -eq 'arsenal_wheel'){ & ./build/arsenal_wheel_test.exe build/arsenal-wheel.bmp build/arsenal-pc.bmp }
            elseif($test -eq 'wrist_hud'){ & ./build/wrist_hud_test.exe build/wrist-hud.bmp }
            else { & "./build/$($test)_test.exe" }
            if($LASTEXITCODE){throw "$test tests failed $LASTEXITCODE"}
        }
        Add-Type -AssemblyName System.Drawing
        foreach($file in Get-ChildItem build/gloves-*.bmp,build/fletcher-wheel.bmp,build/katana.bmp,build/cln.bmp,build/nrg.bmp,build/wrist-hud.bmp,build/mods-*.bmp,build/arsenal-*.bmp,build/hl2*.bmp){
            $bitmap=[Drawing.Image]::FromFile($file.FullName)
            try { $bitmap.Save([IO.Path]::ChangeExtension($file.FullName,'.png'),[Drawing.Imaging.ImageFormat]::Png) }
            finally { $bitmap.Dispose() }
        }
    }
    if($HostTest) {
        Invoke-Compile tests/host.cpp @libs -o build/host.exe
        & ./stage.ps1 -HostOnly
        $old=$env:DIMOBOX_HRVR
        try {
            $env:DIMOBOX_HRVR='hands'
            $wd=Join-Path $PWD 'build/host-test'
            $proc=Start-Process -FilePath "$wd/host.exe" -WorkingDirectory $wd -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput "$wd/report.txt"
            Get-Content "$wd/DimoboxVR.log"
            if($proc.ExitCode -ne 0 -or !(Select-String -Quiet -Path "$wd/DimoboxVR.log" -SimpleMatch 'depth=valid') -or !(Select-String -Quiet -Path "$wd/report.txt" -SimpleMatch 'frame=180')) {throw 'D3D11 host test failed'}
        } finally { $env:DIMOBOX_HRVR=$old }
    }
} finally {Pop-Location}
