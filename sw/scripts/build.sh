#!/usr/bin/env bash
# Configure + build into sw/build (or $BUILD_DIR).
#   scripts/build.sh [--release|--debug] [--static] [extra cmake args...]
set -euo pipefail
SW="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$SW/build}"
TYPE=RelWithDebInfo
ARGS=()
for a in "$@"; do
  case "$a" in
    --release) TYPE=Release ;;
    --debug) TYPE=Debug ;;
    --static) ARGS+=(-DDGXI_STATIC_RUNTIME=ON) ;;
    *) ARGS+=("$a") ;;
  esac
done
cmake -S "$SW" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE="$TYPE" "${ARGS[@]}"
cmake --build "$BUILD_DIR" -j"$(nproc)"
echo "built: $BUILD_DIR/dgx-indicatord ($(uname -m), $TYPE)"
