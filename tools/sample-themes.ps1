# Run with PowerShell 7. Draw original sample assets and embed them in portable UTF-8 JSON.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$folder = Join-Path $PSScriptRoot '..\output\windows\themes'
New-Item -Path $folder -ItemType Directory -Force | Out-Null
function Get-PaletteColor([string] $value) { [Drawing.ColorTranslator]::FromHtml($value) }
function New-ThemeImage([string]$kind, [bool]$dark) {
    $width = switch ($kind) { 'background' {1440} 'cover' {512} default {192} }
    $height = if ($kind -eq 'background') {900} else {$width}
    $canvas = [Drawing.Bitmap]::new($width,$height)
    $g = [Drawing.Graphics]::FromImage($canvas)
    $g.SmoothingMode = 'AntiAlias'
    $g.ScaleTransform($width/1000.0,$height/1000.0)
    function Add-Disc([string]$hex,[double]$x,[double]$y,[double]$diameter,[int]$alpha=255) {
        $brush=[Drawing.SolidBrush]::new([Drawing.Color]::FromArgb($alpha,(Get-PaletteColor $hex)))
        $g.FillEllipse($brush,[single]($x-$diameter/2),[single]($y-$diameter/2),[single]$diameter,[single]$diameter)
        $brush.Dispose()
    }
    function Set-Gradient([string]$top,[string]$bottom) {
        $brush=[Drawing.Drawing2D.LinearGradientBrush]::new([Drawing.Point]::new(0,0),[Drawing.Point]::new(0,1001),(Get-PaletteColor $top),(Get-PaletteColor $bottom))
        $g.FillRectangle($brush,0,0,1000,1000)
        $brush.Dispose()
    }
    if ($kind -in 'play','pause') {
        if ($dark) { Set-Gradient '#FFE4B7' '#FF8FAF'; $ink='#34183C' }
        else { Set-Gradient '#167A70' '#134954'; $ink='#FFFFFF' }
        $brush=[Drawing.SolidBrush]::new((Get-PaletteColor $ink))
        if ($kind -eq 'play') {
            $g.FillPolygon($brush,[Drawing.Point[]]@([Drawing.Point]::new(380,260),[Drawing.Point]::new(380,740),[Drawing.Point]::new(746,500)))
        } else {
            $g.FillRectangle($brush,330,280,116,440)
            $g.FillRectangle($brush,554,280,116,440)
        }
        $brush.Dispose()
    } elseif ($kind -eq 'logo') {
        $color=if($dark){'#FFB99C'}else{'#14776B'}
        Add-Disc $color 500 500 920
        Add-Disc $(if($dark){'#292344'}else{'#F7FFF3'}) 500 500 390
        Add-Disc $color 500 500 144
        Add-Disc '#FFFFFF' 725 251 133 205
    } else {
        $large=$kind -eq 'background'
        if ($dark) {
            Set-Gradient '#161731' '#865A9D'
            $hills=@('#634C92','#4C4074','#382D60','#211F42')
            $sun='#FFD3A9'
        } else {
            Set-Gradient '#C2E9E5' '#FFF2C3'
            $hills=@('#A4CEC4','#6FBAAB','#409893','#1C6269')
            $sun='#FFC770'
        }
        $random=[Random]::new(18)
        if ($dark) {
            for($i=0;$i -lt 200;$i++) {
                Add-Disc '#FFFAE0' ($random.Next(999)) ($random.Next(720)) ($random.Next(1,5)) ($random.Next(50,235))
            }
        }
        $sx=if($large){808}else{619}
        $sy=if($large){485}else{382}
        $diameter=if($large){133}else{310}
        $g.TranslateTransform($sx,$sy)
        if($large) { $g.ScaleTransform(1,1.6) }
        Add-Disc $sun 0 0 ($diameter*1.7) 22
        Add-Disc $sun 0 0 ($diameter*1.32) 42
        Add-Disc $sun 0 0 $diameter
        if ($dark) { Add-Disc '#443867' ($diameter*0.17) (-$diameter*0.14) ($diameter*0.83) }
        $g.ResetTransform()
        $g.ScaleTransform($width/1000.0,$height/1000.0)
        for ($j=0; $j -lt 4; ++$j) {
            $points=[Collections.Generic.List[Drawing.PointF]]::new()
            for($i=0; $i -le 1000; $i+=4) {
                $y=590+85*$j+78*[Math]::Sin($i/159+1.39*$j)+32*[Math]::Cos($i/63+2.3*$j)
                $points.Add([Drawing.PointF]::new($i,$y))
            }
            $points.Add([Drawing.PointF]::new(1000,1000))
            $points.Add([Drawing.PointF]::new(0,1000))
            $brush=[Drawing.SolidBrush]::new((Get-PaletteColor $hills[$j]))
            $g.FillPolygon($brush,$points.ToArray())
            $brush.Dispose()
        }
    }
    $stream=[IO.MemoryStream]::new()
    $canvas.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
    $data='data:image/png;base64,'+[Convert]::ToBase64String($stream.ToArray())
    $g.Dispose(); $canvas.Dispose(); $stream.Dispose()
    return $data
}
foreach($dark in @($true,$false)) {
    if($dark) {
        $name='보랏빛 달밤'
        $base='dark'
        $palette=[ordered]@{
            background='#141427';player='#1E1B37';field='#352E53';hover='#292442'
            selected='#473656';rule='#4E476A';text='#FFF8F2';sub='#E4DBEE';faint='#C2B8D9'
            accent='#FFC9A6';primary='#FFC1A1';onPrimary='#331B35';danger='#FFABBD'
        }
        $borders=[ordered]@{
            search=@{width=1;color='#8975A5';radius=18}
            button=@{width=1;color='#9074A1';radius=16}
            primaryButton=@{width=0;radius=20}
            chip=@{width=0;radius=17}
            cover=@{width=2;color='#E6B6C4';radius=12}
            selectedRow=@{width=1.5;color='#E39DAB';radius=15}
            card=@{width=1;color='#675480';radius=16}
            play=@{width=2;color='#FFE3C4';radius=23}
            currentLyric=@{width=1.5;color='#F2B69D';radius=10}
        }
    } else {
        $name='바다 정원'
        $base='light'
        $palette=[ordered]@{
            background='#F5FBF5';player='#E2F3EA';field='#F4FCF7';hover='#E6F4ED'
            selected='#CEEBDE';rule='#A3C8C1';text='#16383E';sub='#30555B';faint='#416564'
            accent='#075E60';primary='#075D56';onPrimary='#FFFFFF';danger='#A74123'
        }
        $borders=[ordered]@{
            search=@{width=1.5;color='#53877B';radius=5}
            button=@{width=1;color='#609087';radius=5}
            primaryButton=@{width=0;radius=6}
            chip=@{width=0;radius=5}
            cover=@{width=2;color='#FDF7DC';radius=5}
            selectedRow=@{width=2;color='#26786A';radius=6}
            card=@{width=1;color='#7DB5A7';radius=6}
            play=@{width=1.5;color='#0C5154';radius=10}
            currentLyric=@{width=2;color='#377F79';radius=5}
        }
    }
    $images=[ordered]@{}
    foreach($part in @('background','cover','logo','play','pause')) { $images[$part]=New-ThemeImage $part $dark }
    $images['empty']=$images['cover']
    $borders['empty']=@{radius=22;width=2;color=$palette.accent}
    $theme=[ordered]@{
        version=1;name=$name;base=$base;colors=$palette;borders=$borders
        backgroundOpacity=$(if($dark){0.55}else{0.35});images=$images
    }
    $json=ConvertTo-Json -InputObject $theme -Depth 8
    [IO.File]::WriteAllText((Join-Path $folder "$name.soritheme"),$json,[Text.UTF8Encoding]::new($false))
}
