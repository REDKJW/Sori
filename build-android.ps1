param([switch]$Release,[switch]$Offline,[switch]$Check)
$ErrorActionPreference='Stop'
if (!$env:JAVA_HOME) { $env:JAVA_HOME = "$env:ProgramFiles\Android\Android Studio\jbr" }
if (!$env:ANDROID_HOME) { $env:ANDROID_HOME = "$HOME\AppData\Local\Android\Sdk" }
Push-Location (Join-Path $PSScriptRoot android)
try {
    $variant = if ($Release) { 'Release' } else { 'Debug' }
    . "$PSScriptRoot/android/apk-tools.ps1"
    if ($Release -and $env:SORI_SIGNING_DIR) {
        foreach ($name in @('sori.p12','password')) {
            if (!(Test-Path -LiteralPath (Join-Path $env:SORI_SIGNING_DIR $name) -PathType Leaf)) {
                throw 'Incomplete external signing directory'
            }
        }
    } elseif ($Release -and !(Test-Path signing/sori.p12)) {
        New-Item -Type Directory -Force signing | Out-Null
        if (!(Test-Path signing/password)) {
            $data = New-Object byte[] 32
            [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($data)
            [IO.File]::WriteAllText((Join-Path (Get-Location) 'signing/password'),[Convert]::ToBase64String($data))
        }
        & "$env:JAVA_HOME\bin\keytool.exe" -genkeypair -alias sori -storetype PKCS12 -keystore signing/sori.p12 -storepass:file signing/password -keyalg RSA -keysize 3072 -validity 11000 -dname 'CN=Sori Android'
        if ($LASTEXITCODE) { throw 'Key generation failed' }
    }
    $tasks = @(":app:assemble$variant")
    if ($Check) { $tasks += @(":app:test${variant}UnitTest", ":app:lint$variant", ":app:assembleDebugAndroidTest") }
    if ($Offline) { $tasks += '--offline' }
    & .\gradlew.bat @tasks
    if ($LASTEXITCODE) { throw 'Build failed' }
    $type = $variant.ToLowerInvariant()
    $apk = "app/build/outputs/apk/$type/app-$type.apk"
    if ($Check) { Assert-SoriTests "app/build/test-results/test${variant}UnitTest" }
    $tools = Get-SoriBuildTools
    & "$tools/apksigner.bat" verify --verbose $apk
    if ($LASTEXITCODE) { throw 'Invalid APK signature' }
    if ($Release) { & "$PSScriptRoot/android/verify-apk.ps1" -Candidate (Resolve-Path -LiteralPath $apk).Path }
    Get-FileHash -LiteralPath $apk | Format-List
} finally { Pop-Location }
