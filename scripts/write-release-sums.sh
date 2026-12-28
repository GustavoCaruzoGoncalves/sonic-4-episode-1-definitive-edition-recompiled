#!/usr/bin/env bash
# Write one SHA256SUMS.txt covering every artifact in a unified release.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
OUT_DIR="${OUT_DIR:-$REPO_DIR/build/dist}"
VERSION="$(sed -n 's/^version = "\([^"]*\)"/\1/p' "$REPO_DIR/launcher/Cargo.toml" | head -1)"

cd "$OUT_DIR"
files=(
    "Sonic4-Recompiled-Linux-x86_64-Portable-v${VERSION}.tar.gz"
    "Sonic4-Recompiled-Linux-x86_64-v${VERSION}.AppImage"
    "Sonic4-Recompiled-Linux-x86_64-v${VERSION}.deb"
    "Sonic4-Recompiled-Linux-x86_64-v${VERSION}.rpm"
    "Sonic4-Recompiled-Windows-x64-Portable-v${VERSION}.zip"
    "Sonic4-Recompiled-Windows-x64-Setup-v${VERSION}.exe"
    "Sonic4-Recompiled-Android-ARM64-v${VERSION}.apk"
    "Sonic4-Recompiled-Nintendo-Switch-v${VERSION}.zip"
)
for file in "${files[@]}"; do
    [[ -f "$file" ]] || { echo "ERROR: missing release asset: $file" >&2; exit 1; }
done
sha256sum "${files[@]}" | tee SHA256SUMS.txt
