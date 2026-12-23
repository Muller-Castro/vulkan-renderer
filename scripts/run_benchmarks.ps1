# Runs the benchmark matrix on a built renderer and writes summaries + CSV files.
# Usage: scripts/run_benchmarks.ps1 [-BuildDir build\Release] [-OutDir out\benchmarks]
param(
    [string]$BuildDir = "build",
    [string]$OutDir = "out/benchmarks",
    [int]$Frames = 120,
    [int]$Warmup = 30
)

$ErrorActionPreference = "Stop"

$bin = Join-Path $BuildDir "vulkan_renderer.exe"
if (-not (Test-Path $bin)) {
    $bin = Join-Path $BuildDir "vulkan_renderer"
}
if (-not (Test-Path $bin)) {
    throw "error: vulkan_renderer not found in '$BuildDir' (build a release preset first and pass -BuildDir)"
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

function Invoke-Benchmark {
    param(
        [string]$Name,
        [string[]]$ExtraArgs = @()
    )
    Write-Host "===== $Name"
    $csv = Join-Path $OutDir "$Name.csv"
    $log = Join-Path $OutDir "$Name.txt"
    & $bin --benchmark --frames $Frames --warmup $Warmup --csv $csv @ExtraArgs |
        Tee-Object -FilePath $log
    # Windows PowerShell 5.1 does not throw on a nonzero native exit with ErrorActionPreference=Stop.
    if ($LASTEXITCODE -ne 0) {
        throw "error: benchmark '$Name' failed with exit code $LASTEXITCODE"
    }
}

Invoke-Benchmark "baseline-553-720"
Invoke-Benchmark "no-shadow-cull-553-720" @("--no-shadow-cull")
Invoke-Benchmark "no-depth-prepass-553-720" @("--no-depth-prepass")
Invoke-Benchmark "no-bloom-553-720" @("--no-bloom")
Invoke-Benchmark "cpu-cull-553-720" @("--no-gpu-cull")
Invoke-Benchmark "single-threaded-553-720" @("--single-threaded")
Invoke-Benchmark "baseline-4096-720" @("--instances", "4096")
Invoke-Benchmark "cpu-cull-4096-720" @("--instances", "4096", "--no-gpu-cull")
Invoke-Benchmark "single-threaded-4096-720" @("--instances", "4096", "--single-threaded")
Invoke-Benchmark "no-depth-prepass-4096-720" @("--instances", "4096", "--no-depth-prepass")
Invoke-Benchmark "baseline-553-1080" @("--width", "1920", "--height", "1080")
Invoke-Benchmark "baseline-4096-1080" @("--width", "1920", "--height", "1080", "--instances", "4096")
Invoke-Benchmark "wide-baseline-720" @("--scene", "wide")
Invoke-Benchmark "wide-no-shadow-cull-720" @("--scene", "wide", "--no-shadow-cull")
