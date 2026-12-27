# WebAssembly toolchain for SGP_Web. Run from the repository root.
param(
    [string]$InstallDir = "$PSScriptRoot\emsdk",
    [string]$Version    = "6.0.9"
)

$ErrorActionPreference = "Stop"

if (Test-Path "$InstallDir\emsdk.bat") {
    Write-Host "[emsdk] already present at $InstallDir (delete to re-setup)" -ForegroundColor Yellow
} else {
    Write-Host "[emsdk] cloning into $InstallDir ..." -ForegroundColor Cyan
    git clone --depth 1 https://github.com/emscripten-core/emsdk.git $InstallDir
    if ($LASTEXITCODE -ne 0) { throw "git clone failed" }
}

Push-Location $InstallDir
try {
    Write-Host "[emsdk] installing $Version (downloads toolchain, ~300 MB) ..." -ForegroundColor Cyan
    .\emsdk.bat install $Version
    if ($LASTEXITCODE -ne 0) { throw "emsdk install failed" }

    .\emsdk.bat activate $Version
    if ($LASTEXITCODE -ne 0) { throw "emsdk activate failed" }
}
finally { Pop-Location }
Write-Host "Build with python -B SGP_Web/build.py"
