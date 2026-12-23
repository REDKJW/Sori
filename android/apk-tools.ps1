function Get-SoriBuildTools {
    $available=foreach ($dir in Get-ChildItem -LiteralPath "$env:ANDROID_HOME/build-tools" -Directory) {
        $value=[version]'0.0'
        if ([version]::TryParse($dir.Name,[ref]$value) -and
            (Test-Path -LiteralPath "$($dir.FullName)/apksigner.bat") -and
            (Test-Path -LiteralPath "$($dir.FullName)/zipalign.exe") -and
            (Test-Path -LiteralPath "$($dir.FullName)/aapt2.exe")) {
            [pscustomobject]@{Version=$value;Path=$dir.FullName}
        }
    }
    $latest=$available | Sort-Object Version -Descending | Select-Object -First 1
    if (!$latest) { throw 'No complete Android build tools found' }
    $latest.Path
}

function Assert-SoriReleaseSigner([string]$tools,[string]$apk) {
    $expected='f1cb278c8729968f9d4427c3f1433cadf13471c5ee767fc07f3a7ec65d085799'
    $certs=& "$tools/apksigner.bat" verify --print-certs $apk
    if ($LASTEXITCODE) { throw 'Invalid APK signature' }
    $hashes=@($certs | ForEach-Object {
        if ($_ -match 'certificate SHA-256 digest:\s*([0-9a-f]{64})\s*$') { $Matches[1] }
    })
    if (!$hashes.Count -or @($hashes | Where-Object { $_ -ne $expected }).Count) {
        throw "Release signer does not match the official Sori certificate"
    }
}

function Assert-SoriTests([string]$folder) {
    $count=0
    foreach ($report in Get-ChildItem -LiteralPath $folder -Filter 'TEST-*.xml' -File) {
        [xml]$data=Get-Content -LiteralPath $report.FullName -Encoding UTF8 -Raw
        $suite=$data.testsuite
        if ([int]$suite.errors -or [int]$suite.failures) { throw "Failed tests in $report" }
        $count+=[int]$suite.tests-[int]$suite.skipped
    }
    if ($count -lt 1) { throw 'No unit tests ran' }
    Write-Output "$count unit tests passed"
}
