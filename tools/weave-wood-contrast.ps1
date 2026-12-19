#requires -Version 7.3
# Retain all artwork from 04, including the cover used for tracks without artwork.
param([string] $Destination = (Join-Path $PSScriptRoot '../output/windows/themes'))
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot '../output/windows/themes/원목과 패브릭 · 04.soritheme'
$theme = Get-Content -LiteralPath $source -Raw -Encoding utf8 | ConvertFrom-Json -AsHashtable
if ($theme.name -ne '원목과 패브릭 · 04' -or $theme.version -ne 1) { throw 'Expected the approved Sori 04 theme.' }
$theme.name = '원목과 패브릭 · 04 대비'

# One shared ink palette covers the wall, settings and list rows. The player
# underlay also fills dialogs. Both textured bars keep their original opacity.
$theme.backgroundOpacity = 0.45
$body = @{
    background='#0D0E0F'; player='#202221'; hover='#191B1A'; selected='#646864'
    field='#333634'; rule='#A5A6A0'; text='#FAF9F4'; sub='#F1F1EC'; faint='#EBEBE8'
    accent='#FCFBF6'; primary='#EEEDE3'; onPrimary='#171A18'; danger='#FFE7D8'
}
foreach ($key in $body.Keys) { $theme.colors[$key] = $body[$key] }

# Chip includes the three right-hand settings actions and the library filters.
# Button includes Save again and the numeric controls on Playback.
$frames = @{
    chip=@('#EBEBE4',1.6); button=@('#D2D5CF',1.4); primaryButton=@('#FAF9F3',1)
    card=@('#868985',1); search=@('#C4C6C0',1.25); dialog=@('#A2A69F',1)
    selectedRow=@('#F2F1EB',1.6); currentLyric=@('#F2F1EB',1.6)
}
foreach ($key in $frames.Keys) {
    $frame = $theme.borders[$key]
    $frame['color'] = $frames[$key][0]
    $frame['width'] = $frames[$key][1]
}
$json = ($theme | ConvertTo-Json -Depth 8).Replace("`r`n","`n") + "`n"
$data = [Text.Encoding]::UTF8.GetBytes($json)
if ($data.Length -gt 12MB) { throw 'Theme exceeds 12 MiB.' }
$folder = [IO.Directory]::CreateDirectory($Destination)
$path = Join-Path $folder.FullName ($theme.name + '.soritheme')
if ([IO.File]::Exists($path)) {
    if ((Get-FileHash -LiteralPath $path).Hash -ne [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data))) {
        throw 'Use -Destination with a new folder to preserve the earlier edition.'
    }
} else {
    $stream = [IO.File]::Open($path, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
    try { $stream.Write($data) } finally { $stream.Dispose() }
}
Get-Item -LiteralPath $path
