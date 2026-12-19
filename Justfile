# Developer commands for vulkan-renderer. Run `just` to list recipes.
set shell := ["bash", "-euo", "pipefail", "-c"]

# List available recipes.
default:
    @just --list

# Configure and build the debug preset.
build:
    cmake --preset linux-debug
    cmake --build --preset linux-debug

# Configure and build the release preset.
release:
    cmake --preset linux-release
    cmake --build --preset linux-release

# Run the unit tests.
test: build
    ctest --test-dir build --output-on-failure

# Run the interactive renderer; extra arguments are forwarded.
[positional-arguments]
run *args: build
    ./build/vulkan_renderer "$@"

# Render a headless PNG screenshot; extra arguments are forwarded.
[positional-arguments]
screenshot *args: build
    ./build/vulkan_renderer --headless --screenshot out.png --frames 3 "$@"

# Run unit tests and a software-Vulkan (lavapipe) headless smoke test (Linux).
smoke: build
    #!/usr/bin/env bash
    set -euo pipefail
    ctest --test-dir build --output-on-failure
    icd=$(ls /usr/share/vulkan/icd.d/lvp_icd*.json 2>/dev/null | head -n1 || true)
    if [ -n "$icd" ]; then export VK_ICD_FILENAMES="$icd"; fi
    ./build/vulkan_renderer --headless --screenshot out-smoke.png --frames 2

# Run the headless benchmark; extra arguments are forwarded.
[positional-arguments]
bench *args: release
    ./build/vulkan_renderer --benchmark --headless "$@"

# Recompile HLSL shaders to SPIR-V (requires DXC).
shaders:
    cmake --build build --target shaders

# Install git hooks (pre-commit).
hooks:
    pre-commit install --install-hooks

# Format C/C++ sources.
format:
    pre-commit run clang-format --all-files

# Run all pre-commit checks.
lint:
    pre-commit run --all-files

# Remove build outputs and generated screenshots.
clean:
    rm -rf build out.png out-smoke.png
