param(
    [string]$Config = "Release",
    [string]$BuildDir = "build"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
Push-Location $RepoRoot
try {
    Write-Host "[1/3] Configuring CMake ($BuildDir)..." -ForegroundColor Cyan
    cmake -S . -B $BuildDir -DBUILD_TESTS=ON

    Write-Host "[2/3] Building smart-ssh + GoogleTest suite ($Config)..." -ForegroundColor Cyan
    cmake --build $BuildDir --config $Config

    Write-Host "[3/3] Running full test suite (GoogleTest + Python RPi Vault)..." -ForegroundColor Cyan
    ctest --test-dir $BuildDir -C $Config --output-on-failure
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
    Write-Host "[+] All tests passed!" -ForegroundColor Green
} finally {
    Pop-Location
}
