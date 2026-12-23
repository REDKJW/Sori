param([switch]$Test, [switch]$CoreOnly, [switch]$Stage)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    if ($LASTEXITCODE) { throw "Configuration failed" }
    cmake --build build --config Release -- /m:1 /nr:false
    if ($LASTEXITCODE) { throw "Compilation failed" }
    if ($Test -or $CoreOnly) {
        & .\tests\run.ps1 -CoreOnly:$CoreOnly
        if ($LASTEXITCODE) { throw "Tests failed" }
    }
    $exe = 'build\Release\Sori.exe'
    if ($Stage) {
        New-Item -ItemType Directory -Force -Path output\windows | Out-Null
        Copy-Item -LiteralPath $exe -Destination output\windows\Sori.exe -Force
        Copy-Item -LiteralPath vendor\xiph\NOTICE.txt -Destination output\windows\NOTICE.txt -Force
        $exe = 'output\windows\Sori.exe'
    }
    Get-Item -LiteralPath $exe | Select-Object FullName,Length
} finally { Pop-Location }
