param([string]$Candidate)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..").Path
$official = !$Candidate
$profileDir = 'public'
if (!$Candidate) { $Candidate="$root\output\android\Sori-1.4.1-release.apk" }
$apk=Get-Item -LiteralPath $Candidate
if (!$env:JAVA_HOME) { $env:JAVA_HOME = "$env:ProgramFiles\Android\Android Studio\jbr" }
if (!$env:ANDROID_HOME) { $env:ANDROID_HOME = "$HOME\AppData\Local\Android\Sdk" }
. "$PSScriptRoot/apk-tools.ps1"
$tools=Get-SoriBuildTools
if ($official) {
    Assert-SoriReleaseSigner $tools $apk.FullName
    if ((Get-FileHash -LiteralPath $apk.FullName).Hash -ne "921d4d0769783535f82c887ad71108c0c828bd5dec456ee483eac59c6ab5a08d") { throw 'Official package checksum mismatch' }
}
& "$tools/apksigner.bat" verify --verbose $apk.FullName
if ($LASTEXITCODE) { throw 'APK signature check failed' }
& "$tools/zipalign.exe" -c -P 16 4 $apk.FullName
if ($LASTEXITCODE) { throw 'APK alignment check failed' }
$manifest=& "$tools/aapt2.exe" dump badging $apk.FullName
if ($LASTEXITCODE) { throw 'Manifest missing' }
$manifest | Select-String '^package:|^sdkVersion:|^targetSdkVersion:|^uses-permission:|^launchable-activity:'
if (!($manifest -match "package: name='kr\.sori\.player' versionCode='8' versionName='1\.4\.1'") -or ($manifest -match 'application-debuggable')) { throw 'Wrong variant' }
$allowed=@('android.permission.FOREGROUND_SERVICE','android.permission.FOREGROUND_SERVICE_MEDIA_PLAYBACK','android.permission.WAKE_LOCK')
$permissions=@($manifest | ForEach-Object { if ($_ -match "^uses-permission: name='([^']+)'") { $Matches[1] } })
if (Compare-Object $allowed $permissions) { throw 'Unexpected permissions' }
$tree=& "$tools/aapt2.exe" dump xmltree $apk.FullName --file AndroidManifest.xml
if ($LASTEXITCODE -or @($tree -match 'E: activity ').Count -ne 1) { throw 'Wrong activity count' }
foreach ($value in @('android.intent.action.SEND','android.intent.action.SEND_MULTIPLE','audio/*')) {
    if (!($tree -match [regex]::Escape('"'+$value+'"'))) { throw "Missing share contract $value" }
}
if (!($tree -match ':launchMode\(.+\)=2') -or !($tree -match ':documentLaunchMode\(.+\)=3')) { throw 'Share task policy changed' }
Write-Output 'Single activity, audio SEND and SEND_MULTIPLE verified'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$bundle=[IO.Compression.ZipFile]::OpenRead($apk.FullName)
try {
    $faces=@('GreatVibes','Jost','NotoSansKR','NotoSerifKR')
    foreach ($face in $faces) {
        $font=$bundle.GetEntry("assets/fonts/$face.ttf")
        if (!$font -or !$bundle.GetEntry("assets/fonts/$face-OFL.txt")) { throw "Missing typeface/license $face" }
        $stream=$font.Open()
        try { $hash=(Get-FileHash -InputStream $stream -Algorithm SHA256).Hash } finally { $stream.Dispose() }
        if ($hash -ne (Get-FileHash -LiteralPath "$PSScriptRoot/app/src/main/assets/fonts/$face.ttf").Hash) { throw "Font mismatch $face" }
    }
    Write-Output '4 fonts and licenses verified'
    $reader=[IO.StreamReader]::new($bundle.GetEntry('assets/catalog.json').Open())
    try { $catalog=$reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
    $themes="$root/output/windows/themes"
    $sources=@(
        foreach ($name in '테마 - 컨템포러리','테마 - 하이엔드','테마 - 모던 블랙') {
            Get-Item -LiteralPath "$themes/$name.soritheme"
        }
    )
    if (@($catalog.PSObject.Properties).Count -ne $sources.Count) { throw 'Unexpected theme count' }
    $expected=@('assets/catalog.json')
    $expected+=@($faces | ForEach-Object { "assets/fonts/$_.ttf"; "assets/fonts/$_-OFL.txt" })
    $expected+='assets/fonts/NOTICE.txt'
    if (@($catalog.PSObject.Properties).Count -ne $sources.Count -or !$bundle.GetEntry('classes.dex')) { throw 'Incomplete APK' }
    function Assert-SoriAsset([string]$asset,[string]$source) {
        $entry=$bundle.GetEntry("assets/$asset")
        if (!$entry) { throw "Missing asset $asset" }
        $stream=$entry.Open()
        try { $hash=(Get-FileHash -InputStream $stream -Algorithm SHA256).Hash } finally { $stream.Dispose() }
        if ($hash -ne (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash) { throw "Asset mismatch $asset" }
    }
    foreach ($file in $sources) {
        $theme=Get-Content -LiteralPath $file.FullName -Raw -Encoding utf8 | ConvertFrom-Json
        $name=$theme.name
        if ($file.BaseName -cne $name) { throw "Unexpected public theme $name" }
        $asset=$catalog.$name
        if ($asset -cnotmatch '^theme[0-9]+\.soritheme$' -or $expected -contains "assets/$asset") { throw "Invalid catalog mapping $name" }
        Assert-SoriAsset $asset $file.FullName
        $expected+="assets/$asset"
        if ($theme.images.cover) {
            if (!$official) { Assert-SoriAsset "$asset.png" "$PSScriptRoot/app/build/soriAssets/$profileDir/$asset.png" }
            $expected+="assets/$asset.png"
        }
    }
    $actual=@($bundle.Entries.FullName | Where-Object { $_ -clike 'assets/*' -and !$_.EndsWith('/') })
    if (Compare-Object -CaseSensitive $expected $actual) { throw 'Unexpected, missing or duplicate APK assets' }
    Write-Output "$profileDir - $($expected.Count) assets checked including covers"
    if ($bundle.Entries.FullName -match '(\.(p12|jks|mp3|lrc|key)$|^lib/|/password$)') { throw 'Unexpected payload' }
    Write-Output "$($sources.Count) source/asset pairs identical. $($apk.Length) bytes. No native ABI restrictions."
    Get-FileHash -LiteralPath $apk.FullName | Format-List
} finally { $bundle.Dispose() }
