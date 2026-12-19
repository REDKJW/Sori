#requires -Version 7.3
# Rebuild Modern Black from its distributed sleeve and the app icon.
param([string]$OutputDirectory = (Join-Path $PSScriptRoot '../tmp/themes'))
$ErrorActionPreference = 'Stop'
$name = '테마 - 모던 블랙'
$icon = Join-Path $PSScriptRoot '../src/MediaPlayer.ico'
$sourceTheme = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot "../output/windows/themes/$name.soritheme") | ConvertFrom-Json
function Get-SoriSleeveData {
    if ($sourceTheme.name -ne $name -or $sourceTheme.images.cover -notlike 'data:image/png;base64,*') {
        throw 'Expected the bundled Modern Black cover.'
    }
    return $sourceTheme.images.cover
}

function Get-SoriMarkData {
    # Reuse the 256 px PNG entry byte-for-byte. Smaller ICO entries can be DIBs.
    $ico = [IO.File]::ReadAllBytes($icon)
    $count = [BitConverter]::ToUInt16($ico,4)
    for ($i=0; $i -lt $count; $i++) {
        $entry = 6 + $i * 16
        if ($ico[$entry] -or $ico[$entry+1]) { continue }
        $length = [BitConverter]::ToInt32($ico,$entry+8)
        $offset = [BitConverter]::ToInt32($ico,$entry+12)
        if ([Convert]::ToHexString($ico,$offset,8) -eq '89504E470D0A1A0A') {
            return 'data:image/png;base64,' + [Convert]::ToBase64String($ico,$offset,$length)
        }
    }
    throw 'The Sori icon has no 256 px PNG.'
}

$theme = [ordered]@{
    version = 1
    name = $name
    base = 'dark'
    fontFamily = 'Noto Sans KR'
    typography = [ordered]@{
        nowTitle = [ordered]@{fontFamily='Century Gothic'; weight=700; maxSize=48; letterSpacing=23.75}
        nowAlbum = @{letterSpacing=3.6}
        playerTitle = @{letterSpacing=4}
    }
    lyricsButtonStyle = 'primary'
    colors = [ordered]@{
        background='#000000'; header='#000000'; player='#000000'
        text='#FFFFFF'; accent='#FFFFFF'; primary='#FFFFFF'; onPrimary='#000000'
        sub='#E7E7E7'; faint='#BCBCBC'; danger='#FFFFFF'
        field='#171717'; hover='#101010'; selected='#303030'; rule='#303030'
        headerSub='#F1F1F1'; headerRule='#5C5C5C'; headerHover='#191919'
        # Leave room for the shuffle and repeat controls to turn white when active.
        playerSub='#C2C2C2'; playerRule='#656565'; playerFaint='#A6A6A6'
    }
    borders = [ordered]@{
        cover=[ordered]@{width=0; radius=0}
        primaryButton=[ordered]@{width=0; radius=3}
        button=[ordered]@{color='#474747'; width=1; radius=4}
        chip=[ordered]@{width=0; radius=4}
        search=[ordered]@{color='#464646'; width=1; radius=5}
        card=[ordered]@{color='#282828'; width=1; radius=5}
        tab=[ordered]@{width=0; radius=4}
        selectedRow=[ordered]@{width=0; radius=4}
        currentLyric=[ordered]@{width=0; radius=4}
        dialog=[ordered]@{color='#555555'; width=1; radius=6}
        notice=[ordered]@{width=0; radius=4}
    }
    images = [ordered]@{cover=Get-SoriSleeveData; empty=Get-SoriMarkData}
}
$target = Join-Path $OutputDirectory "$name.soritheme"
[IO.Directory]::CreateDirectory($OutputDirectory) | Out-Null
$theme | ConvertTo-Json -Depth 8 | Out-File -LiteralPath $target -Encoding utf8NoBOM -NoClobber
Get-Item -LiteralPath $target
