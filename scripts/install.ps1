# Downloads and installs a prebuilt vulkan-renderer release for Windows (x64).
#
# Usage (choose one):
#
#   # Download and run directly (no file is saved)
#   Invoke-RestMethod https://raw.githubusercontent.com/Muller-Castro/vulkan-renderer/main/scripts/install.ps1 | Invoke-Expression
#
#   # Or download to a file and run it
#   Invoke-WebRequest -Uri "https://raw.githubusercontent.com/Muller-Castro/vulkan-renderer/main/scripts/install.ps1" -OutFile install.ps1; .\install.ps1
#
#   # Or from a clone of this repository
#   .\scripts\install.ps1
#
# Environment variables (optional):
#   VULKAN_RENDERER_REPO         GitHub repository (default: Muller-Castro/vulkan-renderer)
#   VULKAN_RENDERER_VERSION      Release tag to install, e.g. v0.1.0 (default: latest)
#   VULKAN_RENDERER_INSTALL_DIR  Where the binary and its data are installed
#                                (default: %LOCALAPPDATA%\vulkan-renderer)
#   VULKAN_RENDERER_BIN_DIR      Where the launcher shim is created
#                                (default: %USERPROFILE%\.local\bin)

$ErrorActionPreference = "Stop"

$Repo = if ($env:VULKAN_RENDERER_REPO) { $env:VULKAN_RENDERER_REPO } else { "Muller-Castro/vulkan-renderer" }
$Version = if ($env:VULKAN_RENDERER_VERSION) { $env:VULKAN_RENDERER_VERSION } else { "latest" }
$InstallDir = if ($env:VULKAN_RENDERER_INSTALL_DIR) { $env:VULKAN_RENDERER_INSTALL_DIR } else { Join-Path $env:LOCALAPPDATA "vulkan-renderer" }
$BinDir = if ($env:VULKAN_RENDERER_BIN_DIR) { $env:VULKAN_RENDERER_BIN_DIR } else { Join-Path $env:USERPROFILE ".local\bin" }
$Asset = "vulkan-renderer-windows-x64.zip"

if (-not [Environment]::Is64BitOperatingSystem) {
    throw "error: prebuilt packages are only available for Windows x64"
}

if ($Version -eq "latest") {
    $BaseUrl = "https://github.com/$Repo/releases/latest/download"
} else {
    if ($Version -notmatch '^[A-Za-z0-9._-]+$') {
        throw "error: invalid VULKAN_RENDERER_VERSION '$Version'"
    }
    $BaseUrl = "https://github.com/$Repo/releases/download/$Version"
}

$TempDir = Join-Path ([System.IO.Path]::GetTempPath()) ("vulkan-renderer-" + [System.Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $TempDir | Out-Null
try {
    $Archive = Join-Path $TempDir $Asset
    $Sums = Join-Path $TempDir "SHA256SUMS"
    Write-Host "Downloading vulkan-renderer ($Version) from $Repo ..."
    try {
        Invoke-WebRequest -Uri "$BaseUrl/$Asset" -OutFile $Archive -UseBasicParsing
        Invoke-WebRequest -Uri "$BaseUrl/SHA256SUMS" -OutFile $Sums -UseBasicParsing
    } catch {
        throw "error: failed to download the release from $BaseUrl ($($_.Exception.Message))"
    }

    Write-Host "Verifying checksum ..."
    $line = Get-Content -Path $Sums | Where-Object { $_ -match "^\S+\s+$([regex]::Escape($Asset))$" } | Select-Object -First 1
    if (-not $line) {
        throw "error: no checksum entry for $Asset in SHA256SUMS"
    }
    $expected = ($line -split "\s+")[0].ToLowerInvariant()
    $actual = (Get-FileHash -Path $Archive -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $expected) {
        throw "error: checksum mismatch for $Asset (expected $expected, got $actual)"
    }

    New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
    Expand-Archive -Path $Archive -DestinationPath $InstallDir -Force
    $exe = Join-Path $InstallDir "vulkan_renderer.exe"
    if (-not (Test-Path $exe)) {
        throw "error: expected $exe after extraction"
    }

    New-Item -ItemType Directory -Force -Path $BinDir | Out-Null
    $shim = Join-Path $BinDir "vulkan-renderer.cmd"
    Set-Content -Path $shim -Value "@echo off`r`n`"$exe`" %*`r`n" -Encoding ASCII

    Write-Host ""
    Write-Host "Installed vulkan-renderer to $InstallDir"
    Write-Host "Launcher: $shim"
    if ($env:PATH -notlike "*$BinDir*") {
        Write-Host "Note: add $BinDir to your PATH to run 'vulkan-renderer' directly."
    }
    Write-Host "Run `"$exe --help`" to get started."
} finally {
    Remove-Item -Recurse -Force -Path $TempDir -ErrorAction SilentlyContinue
}
