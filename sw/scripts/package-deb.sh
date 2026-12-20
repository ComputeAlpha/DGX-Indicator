#!/usr/bin/env bash
# Build a .deb into sw/dist/.
#   scripts/package-deb.sh                  # native architecture (amd64 or arm64)
#   scripts/package-deb.sh --arch arm64     # in an Ubuntu 24.04 container (docker + qemu binfmt)
#   scripts/package-deb.sh --arch amd64 --image ubuntu:22.04   # older glibc targets
# The .deb depends on the glibc of the build image (24.04 = DGX OS 7).
set -euo pipefail
SW="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ARCH=""
IMAGE="ubuntu:24.04"
while [ $# -gt 0 ]; do
  case "$1" in
    --arch) ARCH="${2:?arch}"; shift ;;
    --image) IMAGE="${2:?image}"; shift ;;
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac
  shift
done
NATIVE="$(dpkg --print-architecture 2>/dev/null || echo unknown)"
mkdir -p "$SW/dist"

if { [ -n "$ARCH" ] && [ "$ARCH" != "$NATIVE" ]; } || [ "$IMAGE" != "ubuntu:24.04" ]; then
  ARCH="${ARCH:-$NATIVE}"
  command -v docker >/dev/null || { echo "docker is required for --arch $ARCH" >&2; exit 1; }
  docker run --rm --platform "linux/$ARCH" -v "$SW":/src:ro -v "$SW/dist":/dist \
    -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" "$IMAGE" bash -euc '
      export DEBIAN_FRONTEND=noninteractive
      apt-get update -qq >/dev/null
      apt-get install -y -qq g++ cmake make dpkg-dev file >/dev/null
      cp -r /src /work && rm -rf /work/build* /work/dist
      /work/scripts/package-deb.sh
      cp /work/dist/*.deb /dist/ && chown "$HOST_UID:$HOST_GID" /dist/*.deb'
  ls -l "$SW/dist"
  exit 0
fi

BUILD_DIR="$SW/build-deb"
cmake -S "$SW" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
      -DDGXI_INSTALL_ETC=ON -DDGXI_BUILD_TESTS=ON -DDGXI_BUILD_SIM=OFF >/dev/null
cmake --build "$BUILD_DIR" -j"$(nproc)"
(cd "$BUILD_DIR" && ctest --output-on-failure -E e2e && cpack -G DEB >/dev/null)
cp "$BUILD_DIR"/*.deb "$SW/dist/"
ls -l "$SW/dist"/*.deb
