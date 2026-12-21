$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..").Path
$apk=Get-Item -LiteralPath "$root\output\android\Sori-1.3.1-release.apk"
if (!$env:JAVA_HOME) { $env:JAVA_HOME = "$env:ProgramFiles\Android\Android Studio\jbr" }
if (!$env:ANDROID_HOME) { $env:ANDROID_HOME = "$HOME\AppData\Local\Android\Sdk" }
$tools=(Get-ChildItem "$env:ANDROID_HOME/build-tools" -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
& "$tools/apksigner.bat" verify --verbose $apk.FullName
if ($LASTEXITCODE) { throw 'APK signature check failed' }
function Get-SoriSigner([string]$path) {
    $cert=& "$tools/apksigner.bat" verify --print-certs $path
    if ($LASTEXITCODE) { throw 'Invalid signer' }
    $result=$cert | Select-String 'certificate SHA-256 digest:'
    if (!$result) { throw 'Missing signing certificate' }
    return $result.Line
}
$original=Join-Path $root 'output/android/Sori-1.3.0-release.apk'
if (Test-Path -LiteralPath $original) {
    if ((Get-SoriSigner $original) -ne (Get-SoriSigner $apk.FullName)) { throw "Signer changed" }
    Write-Output 'Signing certificate matches 1.3.0'
}
& "$tools/zipalign.exe" -c -P 16 4 $apk.FullName
if ($LASTEXITCODE) { throw 'APK alignment check failed' }
$manifest=& "$tools/aapt2.exe" dump badging $apk.FullName
if ($LASTEXITCODE) { throw 'Manifest missing' }
$manifest | Select-String '^package:|^sdkVersion:|^targetSdkVersion:|^uses-permission:|^launchable-activity:'
if (!($manifest -match "package: name='kr.sori.player'") -or ($manifest -match 'application-debuggable')) { throw 'Wrong variant' }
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
    $sources=@(foreach ($name in '컨템포러리','하이엔드','모던 블랙') {
        Get-Item -LiteralPath "$root/output/windows/themes/테마 - $name.soritheme"
    })
    $assets=@($bundle.Entries | Where-Object { $_.FullName -match '^assets/.*\.soritheme$' })
    if ($assets.Count -ne $sources.Count -or !$bundle.GetEntry('classes.dex')) { throw 'Incomplete APK' }
    foreach ($file in $sources) {
        $name=(Get-Content -LiteralPath $file.FullName -Raw -Encoding utf8 | ConvertFrom-Json).name
        $entry=$bundle.GetEntry("assets/$($catalog.$name)")
        $stream=$entry.Open()
        try { $hash=(Get-FileHash -InputStream $stream -Algorithm SHA256).Hash } finally { $stream.Dispose() }
        if ($hash -ne (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash) { throw "Theme mismatch $name" }
    }
    if ($bundle.Entries.FullName -match '(\.(p12|jks|mp3|lrc|key)$|^lib/|/password$)') { throw 'Unexpected payload' }
    Write-Output "$($assets.Count) source/asset pairs identical. $($apk.Length) bytes. No native ABI restrictions."
    Get-FileHash -LiteralPath $apk.FullName | Format-List
} finally { $bundle.Dispose() }
