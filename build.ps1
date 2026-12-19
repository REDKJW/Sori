param([switch]$Test)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    if ($LASTEXITCODE) { throw "Configuration failed" }
    cmake --build build --config Release -- /m:1 /nr:false
    if ($LASTEXITCODE) { throw "Compilation failed" }
    if ($Test) {
        & .\tests\run.ps1
        if ($LASTEXITCODE) { throw "Tests failed" }
    }
    New-Item -ItemType Directory -Force -Path output\windows | Out-Null
    Copy-Item -LiteralPath build\Release\Sori.exe -Destination output\windows\Sori.exe -Force
    Get-Item output\windows\Sori.exe | Select-Object FullName,Length
} finally { Pop-Location }
