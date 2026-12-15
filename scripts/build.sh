#!/usr/bin/env bash
# Usage: scripts/build.sh [Release|Debug]
set -euo pipefail
cd "$(dirname "$0")/.."
cfg="${1:-Release}"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE="$cfg"
cmake --build build
