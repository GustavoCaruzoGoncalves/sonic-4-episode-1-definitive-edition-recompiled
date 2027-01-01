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
        "$REPO_DIR/build/win-runtime/out/ps3-native-module.exe"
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
# A runtime built before the fixed simulation clock would run the game too fast.
if ! grep -aq "PS3RECOMP_FPS_LIMIT" "$RUNTIME_EXE"; then
    echo "ERROR: $RUNTIME_EXE predates runtime/common/frame_timing. Rebuild it with runtime/windows/build_runtime.ps1" >&2
    exit 1
fi
# The online code must be in the runtime too: an older build would ship without rankings.
if ! grep -aq "SONIC4_ONLINE_LIB" "$RUNTIME_EXE"; then
    echo "ERROR: $RUNTIME_EXE predates runtime/common/online. Rebuild it first" >&2
    exit 1
fi
[[ -n "${SONIC4_ONLINE_API:-}" ]] || echo "WARNING: SONIC4_ONLINE_API is not set; this launcher will have no online server" >&2
if [[ -z "$SPIRV_DLL" ]]; then
    for candidate in \
        "$(dirname "$RUNTIME_EXE")/spirv-cross-c-shared.dll"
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
# The online client the game loads: results and rankings. Without it the game plays offline.
cargo build --release --locked --target x86_64-pc-windows-gnu --manifest-path "$REPO_DIR/online-client/game-bridge/Cargo.toml" --target-dir "$REPO_DIR/build/online-bridge"
ONLINE_LIB="$REPO_DIR/build/online-bridge/x86_64-pc-windows-gnu/release/sonic4_online.dll"
[[ -f "$ONLINE_LIB" ]] || { echo "ERROR: sonic4_online.dll missing" >&2; exit 1; }

rm -rf "$STAGE"
mkdir -p "$STAGE/Runtime" "$STAGE/LICENSES"
cp "$LAUNCHER_EXE" "$STAGE/Sonic4RecompLauncher.exe"
cp "$REPO_DIR/recomplauncher.json" "$STAGE/recomplauncher.json"
cp "$RUNTIME_EXE" "$STAGE/Runtime/ps3-native-module.exe"
cp "$ONLINE_LIB" "$STAGE/Runtime/sonic4_online.dll"
# Other editions, from scripts/build-windows-runtime.sh --region: REGIONS="NPUB30127 NPJB00035 NPHB00187" (docs/REGIONS.md).
for id in ${REGIONS:-}; do cp "$REPO_DIR/build/win-runtime-$id/out/ps3-native-module.exe" "$STAGE/Runtime/ps3-native-module-$id.exe"; done
[[ -f "$SPIRV_DLL" ]] || { echo "ERROR: spirv-cross-c-shared.dll not found (set SPIRV_DLL)" >&2; exit 1; }
cp "$SPIRV_DLL" "$STAGE/Runtime/spirv-cross-c-shared.dll"
python3 "$REPO_DIR/scripts/neutral_paths.py" "$STAGE/Sonic4RecompLauncher.exe" "$STAGE/Runtime/sonic4_online.dll"
python3 "$REPO_DIR/scripts/neutral_paths.py" --check "$STAGE"/Runtime/*   # the runtime is known by its hash
cp "$REPO_DIR/launcher/packaging/README_INSTALL.txt" "$STAGE/README.txt"
cp "$REPO_DIR/LICENSE" "$STAGE/LICENSES/LICENSE.txt"
cp "$REPO_DIR/THIRD_PARTY_NOTICES.md" "$STAGE/LICENSES/THIRD_PARTY_NOTICES.md"
cp "$REPO_DIR"/licenses/*.txt "$STAGE/LICENSES/"
cat > "$STAGE/version.json" <<EOF
{
  "schema": 1,
  "name": "Sonic4RecompLauncher",
  "version": "$VERSION",
  "platform": "windows-x64",
  "channel": "$([[ "$VERSION" == *-* ]] && echo prerelease || echo stable)"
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
