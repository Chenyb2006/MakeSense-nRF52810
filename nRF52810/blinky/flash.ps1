# One-click build and flash script for nRF52810 sensor project
# Usage: Right-click -> Run with PowerShell, or run in terminal: .\flash.ps1

$ErrorActionPreference = "Stop"

# Set paths
$toolchainPath = "C:\ncs\toolchains\66cdf9b75e\opt\bin"
$nrfjprog = "C:\Program Files\Nordic Semiconductor\nrf-command-line-tools\bin\nrfjprog.exe"
$projectDir = $PSScriptRoot
$buildDir = "$projectDir\build"
$hexFile = "$buildDir\zephyr\zephyr.hex"

# Add toolchain to PATH
$env:PATH = "$toolchainPath;$toolchainPath\Scripts;" + $env:PATH

Write-Host "======================================" -ForegroundColor Cyan
Write-Host "  nRF52810 Build & Flash Script" -ForegroundColor Cyan
Write-Host "======================================" -ForegroundColor Cyan
Write-Host ""

# Step 1: Build
Write-Host "[1/2] Building..." -ForegroundColor Yellow
Set-Location $buildDir

try {
    & "$toolchainPath\ninja.exe"
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Build FAILED!" -ForegroundColor Red
        exit 1
    }
    Write-Host "Build SUCCESS!" -ForegroundColor Green
} catch {
    Write-Host "Build ERROR: $_" -ForegroundColor Red
    exit 1
}

Write-Host ""

# Step 2: Flash
Write-Host "[2/2] Flashing..." -ForegroundColor Yellow

try {
    & $nrfjprog --program $hexFile --sectorerase --verify --reset
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Flash FAILED!" -ForegroundColor Red
        exit 1
    }
    Write-Host "Flash SUCCESS!" -ForegroundColor Green
} catch {
    Write-Host "Flash ERROR: $_" -ForegroundColor Red
    exit 1
}

Write-Host ""
Write-Host "======================================" -ForegroundColor Cyan
Write-Host "  Done! Device is running." -ForegroundColor Cyan
Write-Host "======================================" -ForegroundColor Cyan

# Keep window open if double-clicked
if ($Host.Name -eq "ConsoleHost") {
    Write-Host ""
    Write-Host "Press any key to exit..."
    $null = $Host.UI.RawUI.ReadKey("NoEcho,IncludeKeyDown")
}
