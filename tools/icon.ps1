$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$sizes = @(16,24,32,48,64,128,256)
$pngs = [System.Collections.Generic.List[byte[]]]::new()
foreach ($n in $sizes) {
    $bitmap = [Drawing.Bitmap]::new($n,$n)
    $g = [Drawing.Graphics]::FromImage($bitmap)
    $g.SmoothingMode = 'AntiAlias'
    $g.ScaleTransform($n/256.0,$n/256.0)
    $bg = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml('#103844'))
    $fg = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml('#7BE4C4'))
    $green = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml('#B5F598'))
    $g.FillEllipse($bg,4,4,248,248)
    $h = @(48,104,158,82,126,56)
    for ($i=0; $i -lt $h.Count; $i++) {
        $brush = if ($i -lt 3) { $fg } else { $green }
        $x = 44+30*$i
        $y = 128-$h[$i]/2
        $g.FillRectangle($brush,$x,($y+9),18,($h[$i]-18))
        $g.FillEllipse($brush,$x,$y,18,18)
        $g.FillEllipse($brush,$x,($y+$h[$i]-18),18,18)
    }
    $buf = [IO.MemoryStream]::new()
    $bitmap.Save($buf,[Drawing.Imaging.ImageFormat]::Png)
    $pngs.Add($buf.ToArray())
    $buf.Dispose();$g.Dispose();$bitmap.Dispose();$bg.Dispose();$fg.Dispose();$green.Dispose()
}
$file = [IO.BinaryWriter]::new([IO.File]::Create((Join-Path $PSScriptRoot '..\src\Sori.ico')))
try {
    $file.Write([uint16]0);$file.Write([uint16]1);$file.Write([uint16]$sizes.Count)
    $offset=6+16*$sizes.Count
    for ($i=0; $i -lt $sizes.Count; $i++) {
        $n=[byte]($sizes[$i]%256)
        $file.Write($n);$file.Write($n);$file.Write([uint16]0)
        $file.Write([uint16]1);$file.Write([uint16]32)
        $file.Write([uint32]$pngs[$i].Length);$file.Write([uint32]$offset)
        $offset+=$pngs[$i].Length
    }
    foreach ($bytes in $pngs) { $file.Write($bytes) }
} finally { $file.Dispose() }
