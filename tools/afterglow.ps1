#requires -Version 7.3
# Build a standalone v1 theme. Reuse the sleeve and brushed metal from the packaged theme.
param([string]$OutputDirectory = (Join-Path $PSScriptRoot '../tmp/themes'))
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot '../output/windows/themes/테마 - 하이엔드.soritheme'
$sourceTheme = Get-Content -LiteralPath $source -Encoding utf8 -Raw | ConvertFrom-Json -AsHashtable
if ($sourceTheme.version -ne 1 -or $sourceTheme.name -ne '테마 - 하이엔드') { throw 'Unexpected source theme' }
foreach ($key in 'cover','player') {
    if ($sourceTheme.images[$key] -notlike 'data:image/png;base64,*') { throw "Missing texture: $key" }
}

Add-Type -AssemblyName System.Drawing
Add-Type -Path (Join-Path $PSScriptRoot 'AfterglowWall.cs')
function New-AfterglowWall {
    $w=1920
    $h=1080
    $bmp=[Drawing.Bitmap]::new($w,$h)
    $stream=[IO.MemoryStream]::new()
    try {
        $pixels=[AfterglowWall]::Render($w,$h)
        $data=$bmp.LockBits([Drawing.Rectangle]::new(0,0,$w,$h),'WriteOnly','Format32bppArgb')
        try {
            [Runtime.InteropServices.Marshal]::Copy($pixels,0,$data.Scan0,$pixels.Length)
        } finally { $bmp.UnlockBits($data) }
        $bmp.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
        return 'data:image/png;base64,' + [Convert]::ToBase64String($stream.ToArray())
    } finally {
        $stream.Dispose()
        $bmp.Dispose()
    }
}
function New-AfterglowPart([string]$part) {
    $size = if ($part -eq 'empty') { 256 } else { 192 }
    $height = if ($part -eq 'header') { 8 } else { $size }
    $bmp = [Drawing.Bitmap]::new($size, $height)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $stream = [IO.MemoryStream]::new()
    $brushes = [Collections.Generic.List[Drawing.Brush]]::new()
    function New-Ink([string]$hex) {
        $brush = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml($hex))
        $brushes.Add($brush)
        return $brush
    }
    function New-Satin([string[]]$stops, [float]$angle) {
        $colors = [Drawing.Color[]]@($stops | ForEach-Object { [Drawing.ColorTranslator]::FromHtml($_) })
        $blend = [Drawing.Drawing2D.ColorBlend]::new($colors.Length)
        $blend.Colors = $colors
        $blend.Positions = [float[]]@(0..($colors.Length-1) | ForEach-Object { $_/($colors.Length-1) })
        $brush = [Drawing.Drawing2D.LinearGradientBrush]::new(
            [Drawing.Rectangle]::new(0,0,192,192), $colors[0], $colors[-1], $angle)
        $brush.InterpolationColors = $blend
        $brushes.Add($brush)
        return $brush
    }
    function Add-RoundFace([float]$radius, [Drawing.Brush]$ink) {
        $g.FillEllipse($ink, [float](96-$radius), [float](96-$radius), [float](2*$radius), [float](2*$radius))
    }
    function Add-SoriWave([Drawing.Brush]$ink) {
        $x = 7
        foreach ($h in 52,112,174,84,138,66) {
            $y = 96-$h/2
            $g.FillRectangle($ink, $x, ($y+8), 17, ($h-16))
            $g.FillEllipse($ink, $x, $y, 17, 17)
            $g.FillEllipse($ink, $x, ($y+$h-17), 17, 17)
            $x += 32
        }
    }
    try {
        $g.SmoothingMode = 'AntiAlias'
        $g.ScaleTransform($size/192, $size/192)
        $metal = New-Satin @('#AD8055','#FFF6DB','#DFB989','#936D48','#FFEAC2','#B78B5E') 51
        $ink = New-Ink '#1D1916'
        switch ($part) {
            'header' {
                # The app shares playerOpacity between the header and footer.
                # Local alpha lets the vertical ribs carry through the navigation only.
                $g.Clear([Drawing.Color]::FromArgb(78,23,20,18))
            }
            'logo' {
                Add-SoriWave (New-Satin @('#FFDFAD','#FFF0CF','#E7B477','#FFE2AF') 60)
            }
            'empty' {
                # Lacquer, concentric grooves and the logo on the centre label.
                Add-RoundFace 93 $metal
                Add-RoundFace 91 $ink
                $vinyl = New-Satin @('#171516','#594D40','#221F1D','#151414','#554A40','#161514') 50
                Add-RoundFace 88 $vinyl
                $pen = [Drawing.Pen]::new([Drawing.Color]::FromArgb(76,229,202,163), 1.1)
                try {
                    for ($r=85; $r -ge 38; $r-=4) { $g.DrawEllipse($pen, (96-$r), (96-$r), (2*$r), (2*$r)) }
                } finally { $pen.Dispose() }
                Add-RoundFace 36 $metal
                Add-RoundFace 34 $ink
                Add-RoundFace 31 (New-Satin @('#D2AC83','#FFF9E7','#E4BE8C') 35)
                $g.TranslateTransform(76,76)
                $g.ScaleTransform(40/192,40/192)
                Add-SoriWave $ink
            }
            { $_ -in 'play','pause' } {
                # Two separate rings with the same geometry in both states.
                $g.Clear([Drawing.ColorTranslator]::FromHtml('#231F1B'))
                Add-RoundFace 95 $metal
                Add-RoundFace 91 $ink
                Add-RoundFace 86 (New-Satin @('#BA8C5A','#FFF3D7','#B99268','#FFF2D3','#C2935F') 133)
                Add-RoundFace 80 (New-Satin @('#423930','#241F1B','#161515') 65)
                $mark = New-Ink '#FFECCE'
                if ($part -eq 'pause') {
                    $g.FillRectangle($mark,70,60,18,72)
                    $g.FillRectangle($mark,104,60,18,72)
                } else {
                    $g.FillPolygon($mark, [Drawing.Point[]]@(
                        [Drawing.Point]::new(74,56), [Drawing.Point]::new(137,96), [Drawing.Point]::new(74,136)))
                }
            }
        }
        $bmp.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
        return 'data:image/png;base64,' + [Convert]::ToBase64String($stream.ToArray())
    } finally {
        foreach ($brush in $brushes) { $brush.Dispose() }
        $g.Dispose()
        $bmp.Dispose()
        $stream.Dispose()
    }
}

$theme = [ordered]@{
    version = 1
    name = '테마 - 하이엔드'
    base = 'dark'
    backgroundOpacity = 1
    playerOpacity = 1
    colors = [ordered]@{
        background='#242220'; player='#252322'; field='#302D2A'
        hover='#3A3632'; selected='#25211E'; rule='#696057'
        text='#FFFDF6'; sub='#F3EEE7'; faint='#E8E0D6'
        accent='#F8D7AA'; primary='#F1D3AA'; onPrimary='#241E18'; danger='#FFCFC2'
    }
    borders = [ordered]@{
        search        = [ordered]@{ color='#92816C'; width=1; radius=4 }
        button        = [ordered]@{ color='#968571'; width=1; radius=4 }
        primaryButton = [ordered]@{ color='#FDEACD'; width=1; radius=4 }
        chip          = [ordered]@{ color='#AF9474'; width=1; radius=3 }
        cover         = [ordered]@{ color='#BEB4A4'; width=1; radius=2 }
        tab           = [ordered]@{ width=0; radius=4 }
        row           = [ordered]@{ width=0; radius=3 }
        selectedRow   = [ordered]@{ color='#BE9B6E'; width=1; radius=3 }
        lyric         = [ordered]@{ width=0; radius=3 }
        currentLyric  = [ordered]@{ color='#B59A79'; width=1; radius=3 }
        slider        = [ordered]@{ width=0; radius=1 }
        play          = [ordered]@{ color='#F6DFC1'; width=0.75; radius=24 }
        card          = [ordered]@{ color='#716557'; width=1; radius=5 }
        dialog        = [ordered]@{ color='#AF9B82'; width=1; radius=5 }
        notice        = [ordered]@{ width=0; radius=3 }
    }
    images = [ordered]@{
        background=New-AfterglowWall; player=$sourceTheme.images.player; cover=$sourceTheme.images.cover
    }
}
foreach ($part in 'header','logo','empty','play','pause') {
    $theme.images[$part] = New-AfterglowPart $part
}
$json = ConvertTo-Json -InputObject $theme -Depth 8
if ([Text.Encoding]::UTF8.GetByteCount($json) -gt 12MB) { throw 'Theme exceeds the v1 limit' }
$folder = New-Item -ItemType Directory -Path $OutputDirectory -Force
$file = Join-Path $folder.FullName ($theme.name + '.soritheme')
if (Test-Path -LiteralPath $file) {
    if ([IO.File]::ReadAllText($file) -cne $json) {
        throw 'A different edition already exists. Choose a new -OutputDirectory to preserve it.'
    }
} else {
    $stream = [IO.File]::Open($file, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
    try {
        $data = [Text.Encoding]::UTF8.GetBytes($json)
        $stream.Write($data,0,$data.Length)
    } finally { $stream.Dispose() }
}
Get-FileHash -LiteralPath $file
