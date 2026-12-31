#!/usr/bin/env bash
# The launcher and the game for a player's card, in a folder of their own: build/switch-release/card.
#   DEVKITPRO=... CLANG=.../clang++ SONIC4_ONLINE_API=<address> scripts/build-switch-release.sh
# Both programs know their folder (NX_APP_ROOT) from the build. Without a dev.token in it, the
# link for development stays closed. The shared sources are always copied again.
# The game's objects are those of build/switch, compiled again for this folder; run scripts/build-switch.sh afterwards to have the usual ones back.
set -euo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
root="${NX_APP_ROOT:-/switch/sonic4-probe/Sonic4Recompiled}"
out="$repo/build/switch-release"; card="$out/card"; log="$out/log"
mkdir -p "$card/game" "$log"
( unset DEVKITPRO; NX_APP_ROOT="$root" NX_LAUNCHER_OUT="$out/launcher" "$repo/scripts/build-switch-launcher.sh" > "$log/launcher.log" 2>&1 ) & launcher=$!
game=0; NX_CONFIGURE="${NX_CONFIGURE:-} --app-root $root" "$repo/scripts/build-switch.sh" --refresh > "$log/game.log" 2>&1 || game=$?
wait "$launcher" || { grep -E "^error|undefined" "$log/launcher.log" | head; echo "launcher failed: $log/launcher.log" >&2; exit 1; }
[[ $game == 0 ]] || { grep -E "error|undefined" "$log/game.log" | cut -c1-300 | head -5; echo "game failed: $log/game.log" >&2; exit 1; }
cp "$out/launcher/sonic4-launcher.nro" "$repo/build/switch/sonic4-game.nro" "$card/"
# Pipelines to prepare while the game starts, so the first run does not stop for them.
seed="${NX_PIPELINE_SEED:-$repo/android/app/src/main/assets/pipeline_seed.list}"     # not in the repository
if [[ -f "$seed" ]]; then cp "$seed" "$card/game/pipeline_seed.list"; else echo "no pipeline list: the first run will stutter" >&2; rm -f "$card/game/pipeline_seed.list"; fi
for f in sonic4-launcher sonic4-game; do grep -a -q "$root" "$card/$f.nro" || { echo "$f does not know $root" >&2; exit 1; }; done
python3 "$repo/scripts/neutral_paths.py" "$card"/*.nro
(cd "$card" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)
ls -lR "$card"
