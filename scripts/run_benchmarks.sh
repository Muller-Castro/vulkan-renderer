#!/usr/bin/env bash
# Runs the benchmark matrix on a built renderer and writes summaries + CSV files.
# Usage: scripts/run_benchmarks.sh [build-dir] [output-dir]
set -euo pipefail

BUILD_DIR="${1:-build}"
OUT_DIR="${2:-out/benchmarks}"
FRAMES="${FRAMES:-120}"
WARMUP="${WARMUP:-30}"
BIN="$BUILD_DIR/vulkan_renderer"

if [[ ! -x "$BIN" ]]; then
    echo "error: $BIN not found or not executable (build the linux-release preset first)" >&2
    exit 1
fi

mkdir -p "$OUT_DIR"

run_benchmark() {
    local name="$1"
    shift
    echo "===== $name"
    "$BIN" --benchmark --frames "$FRAMES" --warmup "$WARMUP" --csv "$OUT_DIR/$name.csv" "$@" |
        tee "$OUT_DIR/$name.txt"
}

run_benchmark baseline-553-720
run_benchmark no-shadow-cull-553-720 --no-shadow-cull
run_benchmark no-depth-prepass-553-720 --no-depth-prepass
run_benchmark no-bloom-553-720 --no-bloom
run_benchmark cpu-cull-553-720 --no-gpu-cull
run_benchmark single-threaded-553-720 --single-threaded
run_benchmark baseline-4096-720 --instances 4096
run_benchmark cpu-cull-4096-720 --instances 4096 --no-gpu-cull
run_benchmark single-threaded-4096-720 --instances 4096 --single-threaded
run_benchmark no-depth-prepass-4096-720 --instances 4096 --no-depth-prepass
run_benchmark baseline-553-1080 --width 1920 --height 1080
run_benchmark baseline-4096-1080 --width 1920 --height 1080 --instances 4096
run_benchmark wide-baseline-720 --scene wide
run_benchmark wide-no-shadow-cull-720 --scene wide --no-shadow-cull
