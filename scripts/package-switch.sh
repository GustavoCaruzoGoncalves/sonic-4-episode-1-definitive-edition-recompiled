#!/usr/bin/env bash
# Sonic4-Recompiled-Nintendo-Switch-v<version>.zip from the folder made by
# scripts/build-switch-release.sh (built with NX_APP_ROOT=/switch/Sonic4Recompiled).
#   scripts/package-switch.sh [card folder]
set -euo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
card="${1:-$repo/build/switch-release/card}"
out="${OUT_DIR:-$repo/build/dist}"
root=/switch/Sonic4Recompiled
version="$(sed -n 's/^version = "\([^"]*\)"/\1/p' "$repo/launcher/Cargo.toml" | head -1)"
zip="$out/Sonic4-Recompiled-Nintendo-Switch-v$version.zip"

for f in sonic4-launcher.nro sonic4-game.nro; do
    [[ -f "$card/$f" ]] || { echo "ERROR: $card/$f is missing; run scripts/build-switch-release.sh" >&2; exit 1; }
    [[ "$(head -c 20 "$card/$f" | tail -c 4)" == NRO0 ]] || { echo "ERROR: $f is not a Switch program" >&2; exit 1; }
    grep -aq "$root" "$card/$f" || { echo "ERROR: $f was not built for $root (NX_APP_ROOT)" >&2; exit 1; }
done
python3 "$repo/scripts/neutral_paths.py" --check "$card"/*.nro
grep -aq "$version" "$card/sonic4-launcher.nro" || { echo "ERROR: the launcher is not version $version" >&2; exit 1; }
! grep -aq "NXL_TEST_USER=" "$card/sonic4-launcher.nro" || { echo "ERROR: the launcher is a build for automatic tests (NX_TEST_USER): it never asks which user plays" >&2; exit 1; }
[[ ! -e "$card/dev.token" && ! -e "$card/game/dev.token" ]] || { echo "ERROR: a development key is in $card" >&2; exit 1; }

stage="$(mktemp -d)"; trap 'rm -rf "$stage"' EXIT
app="$stage$root"
mkdir -p "$app/game" "$app/LICENSES" "$out"
cp "$card"/sonic4-{launcher,game}.nro "$app/"
# Other editions, from NX_REGION=... scripts/build-switch.sh, built with the same NX_APP_ROOT (docs/REGIONS.md).
for f in "$card"/sonic4-game-NP*.nro; do
    [[ -f "$f" ]] || continue
    grep -aq "$root" "$f" || { echo "ERROR: $f was not built for $root (NX_APP_ROOT)" >&2; exit 1; }
    cp "$f" "$app/"
done
[[ ! -f "$card/game/pipeline_seed.list" ]] || cp "$card/game/pipeline_seed.list" "$app/game/"
sed "s/@VERSION@/$version/" "$repo/packaging/switch/README.txt" > "$stage/README.txt"
cp "$repo/LICENSE" "$app/LICENSES/LICENSE.txt"
cp "$repo/THIRD_PARTY_NOTICES.md" "$repo"/licenses/*.txt "$repo"/licenses/switch/* "$app/LICENSES/"
cp "$repo/runtime/android/ps3-native/LICENSE" "$app/LICENSES/ps3-native-LICENSE.txt"
cp "$repo/runtime/android/ps3-native/external/ps3recomp/LICENSE" "$app/LICENSES/ps3recomp-LICENSE.txt"
(cd "$app" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)

rm -f "$zip"
(cd "$stage" && zip -qr9 -X "$zip" README.txt switch)
python3 "$repo/tools/security/scan_release.py" --archive "$zip" --deep
ls -lh "$zip"
