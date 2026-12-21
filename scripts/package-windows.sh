#!/usr/bin/env bash
# Cross-build the Windows portable ZIP and NSIS installer from Linux when possible.
# A real player runtime must already exist; this script never fabricates one.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
VERSION="$(sed -n 's/^version = "\([^"]*\)"/\1/p' "$REPO_DIR/launcher/Cargo.toml" | head -1)"
OUT_DIR="${OUT_DIR:-$REPO_DIR/build/dist}"
RUNTIME_EXE="${RUNTIME_EXE:-}"
SPIRV_DLL="${SPIRV_DLL:-}"
STAGE="$REPO_DIR/build/windows-pack/portable"

if [[ -z "$RUNTIME_EXE" ]]; then
    for candidate in \
        "$REPO_DIR/build/win-runtime/out/ps3-native-module.exe" \
        "/home/gustavo/Games/Recomp Library/sonic-4-episode-1-definitive-edition-recompiled/Runtime/ps3-native-module.exe"
    do
        if [[ -f "$candidate" ]]; then
            RUNTIME_EXE="$candidate"
            break
        fi
    done
fi
if [[ -z "$RUNTIME_EXE" || ! -f "$RUNTIME_EXE" ]]; then
    echo "ERROR: Windows runtime ps3-native-module.exe not found." >&2
    exit 1
fi
if [[ -z "$SPIRV_DLL" ]]; then
    for candidate in \
        "$(dirname "$RUNTIME_EXE")/spirv-cross-c-shared.dll" \
        "/home/gustavo/Games/Recomp Library/sonic-4-episode-1-definitive-edition-recompiled/Runtime/spirv-cross-c-shared.dll"
    do
        if [[ -f "$candidate" ]]; then
            SPIRV_DLL="$candidate"
            break
        fi
    done
fi

echo "=== Cross-compiling Windows launcher $VERSION ==="
(
    cd "$REPO_DIR/launcher"
    cargo build --release --locked --target x86_64-pc-windows-gnu
)
LAUNCHER_EXE="$REPO_DIR/launcher/target/x86_64-pc-windows-gnu/release/Sonic4RecompLauncher.exe"
[[ -f "$LAUNCHER_EXE" ]] || { echo "ERROR: Windows launcher was not produced" >&2; exit 1; }

rm -rf "$STAGE"
mkdir -p "$STAGE/Runtime" "$STAGE/LICENSES"
cp "$LAUNCHER_EXE" "$STAGE/Sonic4RecompLauncher.exe"
cp "$REPO_DIR/recomplauncher.json" "$STAGE/recomplauncher.json"
cp "$RUNTIME_EXE" "$STAGE/Runtime/ps3-native-module.exe"
if [[ -n "$SPIRV_DLL" ]]; then
    cp "$SPIRV_DLL" "$STAGE/Runtime/spirv-cross-c-shared.dll"
fi
cp "$REPO_DIR/launcher/packaging/README_INSTALL.txt" "$STAGE/README.txt"
cp "$REPO_DIR/LICENSE" "$STAGE/LICENSES/LICENSE.txt"
cp "$REPO_DIR/THIRD_PARTY_NOTICES.md" "$STAGE/LICENSES/THIRD_PARTY_NOTICES.md"
cat > "$STAGE/version.json" <<EOF
{
  "schema": 1,
  "name": "Sonic4RecompLauncher",
  "version": "$VERSION",
  "platform": "windows-x64",
  "channel": "beta"
}
EOF
cat > "$STAGE/install-kind.json" <<EOF
{"kind":"windows-portable","version":"$VERSION"}
EOF

mkdir -p "$OUT_DIR"
ZIP_OUT="$OUT_DIR/Sonic4-Recompiled-Windows-x64-Portable-v${VERSION}.zip"
rm -f "$ZIP_OUT"
(
    cd "$STAGE"
    zip -qr "$ZIP_OUT" .
)

echo "=== NSIS installer ==="
SETUP_OUT="$OUT_DIR/Sonic4-Recompiled-Windows-x64-Setup-v${VERSION}.exe"
makensis -DVERSION="$VERSION" -DSTAGE="$STAGE" -DOUTFILE="$SETUP_OUT" \
    "$REPO_DIR/packaging/windows/sonic4-setup.nsi"

python3 "$REPO_DIR/tools/security/scan_release.py" --tree "$STAGE" --archive "$ZIP_OUT" --deep

(
    cd "$OUT_DIR"
    sha256sum \
        "Sonic4-Recompiled-Windows-x64-Portable-v${VERSION}.zip" \
        "Sonic4-Recompiled-Windows-x64-Setup-v${VERSION}.exe" \
        | tee SHA256SUMS-windows.txt
)
echo "Windows packages ready in $OUT_DIR"
ls -lh "$ZIP_OUT" "$SETUP_OUT"
