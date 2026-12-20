#!/usr/bin/env bash
# Remove a source install made by install.sh. --purge also removes /etc config.
set -euo pipefail
SW="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$SW/build-release}"
SUDO=""; [ "$(id -u)" -eq 0 ] || SUDO=sudo
if [ -d /run/systemd/system ]; then
  $SUDO systemctl disable --now dgx-indicator.service 2>/dev/null || true
fi
MANIFEST="$BUILD_DIR/install_manifest.txt"
if [ -f "$MANIFEST" ]; then
  while IFS= read -r f; do [ -n "$f" ] && $SUDO rm -f -- "$f"; done < "$MANIFEST"
  echo "removed files listed in $MANIFEST"
else
  echo "no $MANIFEST; nothing removed (was it installed with install.sh?)" >&2
fi
if [ "${1:-}" = "--purge" ]; then
  $SUDO rm -rf /etc/dgx-indicator
fi
if [ -d /run/systemd/system ]; then $SUDO systemctl daemon-reload; fi
command -v udevadm >/dev/null && $SUDO udevadm control --reload-rules || true
