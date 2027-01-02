param(
    [switch]$RunTests,
    [switch]$LaunchBackground
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path

$vcvarsCandidates = @(
    "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
    "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
    "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
    "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
)
$vcvars = $vcvarsCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $vcvars) {
    throw "Could not find Visual Studio 2022 vcvars64.bat. Install Visual Studio 2022 Build Tools (C++ workload)."
}

$steps = "blood check"
if ($RunTests) { $steps += " && blood test" }
$steps += " && blood build bloodrawr.main --opt z -o BloodRawr.exe"

Write-Host "Building BloodRawr..." -ForegroundColor Cyan
cmd /c "`"$vcvars`" >nul && cd /d `"$root`" && $steps"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Built: $root\BloodRawr.exe" -ForegroundColor Green

if ($LaunchBackground) {
    Write-Host "Starting BloodRawr in background tray & registering Explorer context menu..." -ForegroundColor Yellow
    Start-Process -FilePath "$root\BloodRawr.exe" -ArgumentList "--background"
}
