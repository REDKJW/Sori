# Windows PC only. Run after .\build-android.ps1 -Release -Offline -Check.
param([string]$Apk='output/android/Sori-1.4.1-release.apk')
$ErrorActionPreference='Stop'
$studio="$env:ProgramFiles\Android\Android Studio"
$tools="$studio\plugins\design-tools"
$java="$studio\jbr\bin"
$kotlin=Get-ChildItem "$HOME/.gradle/caches/modules-2/files-2.1/org.jetbrains.kotlin/kotlin-stdlib/2.2.21" -Recurse -Filter 'kotlin-stdlib-2.2.21.jar' | Select-Object -First 1 -ExpandProperty FullName
Push-Location (Resolve-Path "$PSScriptRoot\..")
try {
    $proof=Join-Path $PWD ('tmp/style-check-'+(Get-Date -Format yyyyMMdd-HHmmssfff))
    New-Item -ItemType Directory -Path $proof | Out-Null
    $cp="$tools/lib/layoutlib.jar;$kotlin;$studio/plugins/android/lib/layoutlib-api.jar;$studio/plugins/android/lib/sdk-common.jar;$studio/lib/*;$studio/plugins/android/lib/*;android/app/build/tmp/kotlin-classes/release;$proof"
    & "$java/javac.exe" -d $proof -proc:none -encoding UTF-8 -cp $cp android/tests/StyleCheck.java android/tests/InteractionCheck.java android/tests/Build.java
    if ($LASTEXITCODE) { throw 'Could not compile layoutlib check' }
    & "$java/java.exe" "-Djava.awt.headless=true" "-Dstdout.encoding=UTF-8" -cp $cp StyleCheck "$tools/resources/layoutlib/data" $Apk $proof
    if ($LASTEXITCODE) { throw 'Typography or control check failed' }
    if (@(Get-ChildItem -LiteralPath $proof -Filter 'theme-*.png').Count -ne 5) { throw 'Incomplete render set' }
    if (@(Get-ChildItem -LiteralPath $proof -Filter 'speed-*.png').Count -ne 5) { throw 'Incomplete rate menu render set' }
    if (@(Get-ChildItem -LiteralPath $proof -Filter 'mode-*.png').Count -ne 5) { throw 'Incomplete dark mode render set' }
    Write-Output "Style checks completed. Render directory: $proof"
} finally { Pop-Location }
