# Scripts

Helper scripts for building, running, benchmarking, and verifying `vulkan-renderer` live here.

## Conventions

- **POSIX shell (`.sh`) and PowerShell (`.ps1`)** scripts are paired where the task applies
  to both Linux and Windows (for example, shader compilation or smoke tests). Each script
  should have an equivalent for the other platform when practical.
- Scripts must be **self-contained and path-agnostic**: resolve paths relative to the script
  location or accept them as arguments, never hard-code machine-specific paths or home
  directories.
- Shell scripts start with `#!/usr/bin/env bash` (or `#!/usr/bin/env sh`) and `set -euo
  pipefail`, are marked executable (`chmod +x`), and pass the `shellcheck` pre-commit hook
  (`--severity=warning`).
- Keep the set small: prefer a CMake target, a `just` recipe, or CLI flags when a script is
  not genuinely needed.
- Document each script's purpose and usage below as it is added.

## Scripts

### `run_benchmarks.sh` / `run_benchmarks.ps1`

Runs the benchmark matrix (baseline, `--no-shadow-cull`, `--no-depth-prepass`, `--no-bloom`,
`--no-gpu-cull`, `--single-threaded`, 553/4137/4096 instance scenes, 720p and 1080p, and the
`wide` shadow-culling preset) and writes the console summary plus per-frame CSV files to an
output directory.

```bash
# Linux (build the release preset first)
cmake --preset linux-release && cmake --build --preset linux-release
./scripts/run_benchmarks.sh build out/benchmarks

# Windows (from a Developer PowerShell after building windows-release)
./scripts/run_benchmarks.ps1 -BuildDir build\Release -OutDir out\benchmarks
```

`FRAMES` (default 120) and `WARMUP` (default 30) can be overridden through environment
variables in the shell script, or `-Frames` / `-Warmup` in PowerShell. Use absolute paths or
run from the repository root; the benchmark prints the exact GPU, driver, Vulkan API version,
resolution, instance count, and settings with every run.

### `install.sh` / `install.ps1`

End-user installers for the prebuilt release archives (Linux x86_64 `.tar.gz`, Windows x64
`.zip`) produced by the tag-triggered [Release workflow](../.github/workflows/release.yml). Each
script downloads the latest (or `VULKAN_RENDERER_VERSION`-pinned) archive and `SHA256SUMS` from
GitHub Releases, verifies the SHA-256 checksum, extracts the binary with its `shaders/` and
`assets/` data, and creates a `vulkan-renderer` launcher (`~/.local/bin/vulkan-renderer` on
Linux, `%USERPROFILE%\.local\bin\vulkan-renderer.cmd` on Windows). Override locations with
`VULKAN_RENDERER_INSTALL_DIR` / `VULKAN_RENDERER_BIN_DIR` and the repository with
`VULKAN_RENDERER_REPO`.

Contributors building from source should use the CMake presets in the README; these scripts are
only for running a released build.
