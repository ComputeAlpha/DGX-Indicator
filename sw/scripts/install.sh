#!/usr/bin/env bash
# Build from source and install as a systemd service (amd64 or arm64).
#   scripts/install.sh [--prefix /usr/local] [--no-enable]
# Installs: <prefix>/bin/dgx-indicatord, systemd unit, udev rule,
# /etc/dgx-indicator/dgx-indicator.conf (kept if it already exists).
set -euo pipefail
SW="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX=/usr/local
ENABLE=1
while [ $# -gt 0 ]; do
  case "$1" in
    --prefix) PREFIX="$2"; shift ;;
    --no-enable) ENABLE=0 ;;
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac
  shift
done
SUDO=""; [ "$(id -u)" -eq 0 ] || SUDO=sudo

for tool in cmake g++ make; do
  command -v "$tool" >/dev/null || { echo "missing '$tool': sudo apt install build-essential cmake" >&2; exit 1; }
done

BUILD_DIR="${BUILD_DIR:-$SW/build-release}"
cmake -S "$SW" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
      -DDGXI_BUILD_TESTS=ON >/dev/null
cmake --build "$BUILD_DIR" -j"$(nproc)"
(cd "$BUILD_DIR" && ctest --output-on-failure -E e2e)   # quick sanity; e2e via run-tests.sh

$SUDO cmake --install "$BUILD_DIR"
if [ ! -f /etc/dgx-indicator/dgx-indicator.conf ]; then
  $SUDO install -D -m 0644 "$SW/packaging/dgx-indicator.conf" /etc/dgx-indicator/dgx-indicator.conf
  echo "installed default config /etc/dgx-indicator/dgx-indicator.conf"
else
  echo "keeping existing /etc/dgx-indicator/dgx-indicator.conf"
fi

if command -v udevadm >/dev/null; then
  $SUDO udevadm control --reload-rules || true
  $SUDO udevadm trigger --subsystem-match=tty --action=change || true
fi
if [ -d /run/systemd/system ]; then
  $SUDO systemctl daemon-reload
  if [ "$ENABLE" = 1 ]; then
    $SUDO systemctl enable --now dgx-indicator.service
    $SUDO systemctl restart dgx-indicator.service
    systemctl --no-pager --lines=5 status dgx-indicator.service || true
  fi
fi
echo "done. logs: journalctl -u dgx-indicator -f"
