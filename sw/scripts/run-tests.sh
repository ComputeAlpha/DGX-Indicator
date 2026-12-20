#!/usr/bin/env bash
# Build and run all tests: unit, firmware-style C protocol test, end-to-end.
set -euo pipefail
SW="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$SW/build}"
"$SW/scripts/build.sh" "$@" >/dev/null
cd "$BUILD_DIR" && ctest --output-on-failure
