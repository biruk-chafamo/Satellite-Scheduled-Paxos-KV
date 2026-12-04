#!/bin/bash
# Rebuilds every result from a clean clone: a Release build, the four experiments, the figures.
# Needs CMake, a C++20 compiler and Python 3.
set -euo pipefail
cd "$(dirname "$0")/.."

cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --target orbitkv_bench --parallel 4

mkdir -p results/raw
pids=()
for experiment in latency messages divergence waiting; do
  build-release/orbitkv_bench "bench/configs/$experiment.yaml" "results/raw/$experiment.csv" &
  pids+=($!)
done
for pid in "${pids[@]}"; do wait "$pid"; done

[ -d .venv ] || python3 -m venv .venv
.venv/bin/pip install --quiet -r scripts/requirements.txt
.venv/bin/python scripts/plot.py
