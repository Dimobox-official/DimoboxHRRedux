param([string]$src, [string]$dst, [int]$w = 960)
Add-Type -AssemblyName System.Drawing
$b = [System.Drawing.Image]::FromFile($src)
$h = [int]($b.Height * $w / $b.Width)
$o = New-Object System.Drawing.Bitmap $w, $h
$g = [System.Drawing.Graphics]::FromImage($o); $g.InterpolationMode = 'HighQualityBicubic'; $g.DrawImage($b, 0, 0, $w, $h)
$o.Save($dst, [System.Drawing.Imaging.ImageFormat]::Png); $b.Dispose(); $o.Dispose()
