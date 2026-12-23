param([switch]$CoreOnly)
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
    function New-FormatFixture([string]$name,[string]$codec,[string[]]$extra=@()) {
        ffmpeg -loglevel error -f lavfi -i 'sine=frequency=443:duration=5' -ac 2 -c:a $codec -metadata 'title=Sori' -metadata 'lyrics=[00:01.20]가사' -metadata 'REPLAYGAIN_TRACK_GAIN=-4.5 dB' -metadata 'REPLAYGAIN_TRACK_PEAK=0.83' @extra (Join-Path $work $name)
        if ($LASTEXITCODE) { throw "Cannot generate $name" }
    }
    New-FormatFixture 'tone.flac' flac
    New-FormatFixture 'mono.flac' flac @('-ac','1')
    New-FormatFixture 'high.flac' flac @('-sample_fmt','s32','-ar','96000')
    New-FormatFixture 'tone.wav' pcm_s16le
    New-FormatFixture 'float.wav' pcm_f32le
    New-FormatFixture '24bit.wav' pcm_s24le
    New-FormatFixture 'tone.m4a' aac
    New-FormatFixture 'other.m4a' alac
    New-FormatFixture 'tone.aac' aac
    New-FormatFixture 'tone.ogg' libvorbis
    New-FormatFixture 'tone.opus' libopus
    New-FormatFixture 'opus.ogg' libopus
    New-FormatFixture 'gain.mp3' libmp3lame
    Copy-Item -LiteralPath (Join-Path $work 'tone.wav') -Destination (Join-Path $work 'fake.flac')
    Copy-Item -LiteralPath (Join-Path $work 'tone.ogg') -Destination (Join-Path $work 'fake.opus')
    foreach ($name in @('flac','m4a')) {
        ffmpeg -loglevel error -i (Join-Path $work "tone.$name") -i (Join-Path $work art.png) -map 0:a -map 1:v -c copy -disposition:v attached_pic (Join-Path $work "art.$name")
        if ($LASTEXITCODE) { throw "Cannot embed cover $name" }
    }
    ffmpeg -loglevel error -f lavfi -i 'aevalsrc=0.0001*sin(2*PI*100*t):s=48000:d=1' -c:a flac -sample_fmt s32 (Join-Path $work 'quiet.flac')
    if ($LASTEXITCODE) { throw 'Quiet FLAC generation failed' }
    ffmpeg -loglevel error -f lavfi -i 'anoisesrc=sample_rate=48000:duration=420:color=pink:seed=1357' -ac 1 -c:a aac -b:a 88k (Join-Path $work 'clock.aac')
    if ($LASTEXITCODE) { throw 'Long AAC generation failed' }
    $a = Get-Item (Join-Path $work 'a.mp3')
    $a.IsReadOnly = $true
    $before = (Get-FileHash -LiteralPath $a.FullName).Hash
    $stamp = $a.LastWriteTimeUtc
    try {
        & .\build\Release\checks.exe $work checkpoint
        if ($LASTEXITCODE -ne 37) { throw 'Checkpoint subprocess did not reach intentional abrupt exit' }
        $mode = if ($CoreOnly) { 'core' } else { 'all' }
        & .\build\Release\checks.exe $work $mode
        if ($LASTEXITCODE) { throw "Checks failed with exit code $LASTEXITCODE" }
        if ($before -ne (Get-FileHash -LiteralPath $a.FullName).Hash -or $stamp -ne (Get-Item $a.FullName).LastWriteTimeUtc) { throw 'Original file changed' }
        Write-Host 'PASS T15 read-only source digest and modification time'
        Write-Host "Test evidence: $work"
        Set-Content -LiteralPath tmp/latest-test.txt -Value $work -Encoding utf8
    } finally { $a.IsReadOnly = $false }
} finally { Pop-Location }
