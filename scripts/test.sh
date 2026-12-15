#!/usr/bin/env bash
# Usage: scripts/test.sh [Release|Debug]
set -euo pipefail
"$(dirname "$0")/build.sh" "${1:-Debug}"
cd "$(dirname "$0")/.."
ctest --test-dir build --output-on-failure
