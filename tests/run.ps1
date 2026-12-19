$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '..'
Push-Location $root
try {
    $work = Join-Path (Get-Location) ('tmp\run-' + (Get-Date -Format yyyyMMdd-HHmmss-fff))
    New-Item -ItemType Directory -Path $work -Force | Out-Null
    function New-AudioFixture([string]$name,[int]$hz,[int]$seconds,[string[]]$extra) {
        ffmpeg -loglevel error -f lavfi -i "sine=frequency=$($hz):duration=$seconds" -c:a libmp3lame @extra (Join-Path $work $name)
        if ($LASTEXITCODE) { throw "ffmpeg could not create $name" }
    }
    New-AudioFixture 'a.mp3' 300 180 @('-ac','2','-b:a','128k','-metadata','title=Horizon','-metadata','artist=Yeo','-metadata','album=Still','-metadata','track=3/9','-metadata','disc=1/2')
    New-AudioFixture 'b.mp3' 400 5 @('-ar','48000','-q:a','4','-metadata','title=Night','-metadata','album=Still','-metadata','track=1')
    New-AudioFixture 'c.mp3' 500 1 @('-ar','32000','-q:a','3','-metadata','title=Horizon')
    ffmpeg -loglevel error -f lavfi -i 'color=0x4aaa88:s=120x120' -frames:v 1 (Join-Path $work 'art.png')
    if ($LASTEXITCODE) { throw 'Cover generation failed' }

    # Exercise light/dark inheritance in the isolated run directory.
    $png = 'data:image/png;base64,' + [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $work 'art.png')))
    foreach ($base in 'dark','light') {
        $name = "fixture-$base"
        $theme = @{
            version=1; name=$name; base=$base
            images=@{ background=$png; cover=$png; play=$png }
        }
        if ($base -eq 'dark') {
            $theme.colors=@{ primary='#FFC1A1' }
            $theme.borders=@{ search=@{ radius=18 } }
        } else {
            $theme.colors=@{ text='#16383E' }
            $theme.borders=@{ play=@{ width=1.5; radius=10 } }
        }
        [IO.File]::WriteAllText((Join-Path $work "$name.soritheme"), ($theme | ConvertTo-Json -Depth 5))
    }

    ffmpeg -loglevel error -i (Join-Path $work a.mp3) -i (Join-Path $work art.png) -map 0:a -map 1:v -c copy -id3v2_version 3 (Join-Path $work 'cover.mp3')
    if ($LASTEXITCODE) { throw 'Cover fixture failed' }
    $a = Get-Item (Join-Path $work 'a.mp3')
    $a.IsReadOnly = $true
    $before = (Get-FileHash -LiteralPath $a.FullName).Hash
    $stamp = $a.LastWriteTimeUtc
    try {
        & .\build\Release\checks.exe $work checkpoint
        if ($LASTEXITCODE -ne 37) { throw 'Checkpoint subprocess did not reach intentional abrupt exit' }
        & .\build\Release\checks.exe $work
        if ($LASTEXITCODE) { throw "Checks failed with exit code $LASTEXITCODE" }
        if ($before -ne (Get-FileHash -LiteralPath $a.FullName).Hash -or $stamp -ne (Get-Item $a.FullName).LastWriteTimeUtc) { throw 'Original file changed' }
        Write-Host 'PASS T15 read-only source digest and modification time'
        Write-Host "Test evidence: $work"
        Set-Content -LiteralPath tmp/latest-test.txt -Value $work -Encoding utf8
    } finally { $a.IsReadOnly = $false }
} finally { Pop-Location }
