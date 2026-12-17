$ErrorActionPreference='Stop'
$template = [IO.File]::ReadAllText("$PSScriptRoot\src\dimobox_xr.nut")
foreach($file in 'objects.nut','melee.nut','equipment.nut','terminal.nut','achievements.nut','hl2_game.nut'){
    if(!$template.Contains("// @include $file")){throw "Missing include marker for $file"}
    $template=$template.Replace("// @include $file",[IO.File]::ReadAllText("$PSScriptRoot\src\$file"))
}
[IO.File]::WriteAllText("$PSScriptRoot\build\dimobox_xr.nut",$template,[Text.UTF8Encoding]::new($false))
