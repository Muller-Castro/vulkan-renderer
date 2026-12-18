# Scripts

Helper scripts for building, running, benchmarking, and verifying `vulkan-renderer` live here.

## Conventions

- **POSIX shell (`.sh`) and PowerShell (`.ps1`)** scripts are paired where the task applies
  to both Linux and Windows (for example, shader compilation or smoke tests). Each script
  should have an equivalent for the other platform when practical.
- Scripts must be **self-contained and path-agnostic**: resolve paths relative to the script
  location, never hard-code machine-specific paths or home directories.
- Shell scripts start with `#!/usr/bin/env bash` (or `#!/usr/bin/env sh`) and `set -euo
  pipefail`, are marked executable (`chmod +x`), and pass the `shellcheck` pre-commit hook
  (`--severity=warning`).
- Keep the set small: prefer a CMake target, a `just` recipe, or CLI flags when a script is
  not genuinely needed.
- Document each script's purpose and usage below as it is added.

## Planned helpers

Scripts will be added here when they provide value beyond CMake presets and `just` recipes
(e.g., benchmark comparison/reporting, RenderDoc capture helpers, or CI smoke-test wrappers).
