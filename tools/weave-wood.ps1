#requires -Version 7.3
# Pack the approved Weave-Wood-04 layers for Sori 0.3.0. Preserve existing editions.
param(
    [string] $Destination = (Join-Path $PSScriptRoot '../output/windows/themes'),
    [switch] $Reading
)
$ErrorActionPreference = 'Stop'
$preview = Join-Path $PSScriptRoot '../output/preview'
$art = Join-Path $preview 'weave-wood/04'
$v1 = Get-Content -LiteralPath (Join-Path $preview 'originals/Weave-First.soritheme') -Raw -Encoding utf8 | ConvertFrom-Json -AsHashtable
$v2 = Get-Content -LiteralPath (Join-Path $preview '콘크리트와 패브릭.soritheme') -Raw -Encoding utf8 | ConvertFrom-Json -AsHashtable
if ($v1.base -ne 'light' -or $v2.base -ne 'dark' -or $v1.images.cover -notlike 'data:image/png;base64,*') {
    throw 'Incorrect source themes'
}
function Get-WeavePng([string]$part) {
    $data = [IO.File]::ReadAllBytes((Join-Path $art "$part.png"))
    'data:image/png;base64,' + [Convert]::ToBase64String($data)
}
$top=$v2.colors
$bottom=$v1.colors
$theme=[ordered]@{
    version=1; name='원목과 패브릭 · 04'; base='dark'
    backgroundOpacity=1; headerOpacity=1; playerOpacity=1
    colors=[ordered]@{
        background='#D5D4D1'; field='#EFEEEB'; hover='#CDCBC7'; selected='#D7D7D4'; rule='#878684'
        text='#151618'; sub='#222225'; faint='#2C2B2D'; accent='#202326'; primary='#202326'
        onPrimary='#F8F9F4'; danger='#652A24'
        header='#0D0C0B'; headerText=$top.text; headerSub=$top.sub; headerAccent=$top.accent
        headerPrimary=$top.primary; headerRule='#292827'; headerHover=$top.hover
        player='#BABAB6'; playerText=$bottom.text; playerSub=$bottom.sub; playerAccent=$bottom.accent
        playerPrimary=$bottom.primary; playerOnPrimary=$bottom.onPrimary; playerFaint=$bottom.faint
        playerRule=$bottom.rule; playerField=$bottom.field; playerDanger=$bottom.danger
    }
    borders=$v2.borders
    images=[ordered]@{
        background=Get-WeavePng 'background'
        header=Get-WeavePng 'header'
        player=Get-WeavePng 'player'
        cover=$v1.images.cover
        empty=$v1.images.cover
    }
}
if ($Reading) {
    # Sori 0.3.0 has a single ink palette for all the library columns.
    $theme.name='원목과 패브릭 · 04 읽기'
    $theme.images.background=Get-WeavePng 'reading'
    $theme.colors.text='#111214'
    $theme.colors.sub='#17191A'
    $theme.colors.faint='#1C1D1E'
    $theme.colors.accent='#101815'
    $theme.colors.primary='#121A18'
    $theme.colors.danger='#3B0905'
    $theme.colors.selected='#EFEEE9'
    $theme.colors.hover='#DBDAD5'
}
$json = ($theme | ConvertTo-Json -Depth 8).Replace("`r`n","`n") + "`n"
$payload = [Text.Encoding]::UTF8.GetBytes($json)
if ($payload.Length -gt 12MB) { throw 'Theme exceeds the format limit' }
$dir = [IO.Directory]::CreateDirectory($Destination)
$target = Join-Path $dir.FullName ($theme.name + '.soritheme')
if ([IO.File]::Exists($target)) {
    if ((Get-FileHash -LiteralPath $target).Hash -ne [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($payload))) {
        throw 'A different edition already exists. Use -Destination with a new folder.'
    }
} else {
    $file = [IO.File]::Open($target, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
    try { $file.Write($payload) } finally { $file.Dispose() }
}
Get-Item -LiteralPath $target | Select-Object FullName, Length
