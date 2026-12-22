#!/usr/bin/env bash
# Usage: scripts/build.sh [Release|Debug]
set -euo pipefail
cd "$(dirname "$0")/.."
cfg="${1:-Release}"
# MICCHAIN_VERSION (e.g. v1.2.3) overrides the git-describe version; it is re-evaluated on every configure.
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE="$cfg" ${MICCHAIN_VERSION:+-DMICCHAIN_VERSION="$MICCHAIN_VERSION"}
cmake --build build
