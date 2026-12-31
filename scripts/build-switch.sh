#!/usr/bin/env bash
# Build the Switch target (runtime/switch). Needs devkitA64 with libnx and the SDL2
# portlib (DEVKITPRO), Clang 18 or later (CLANG) and the AOT output of build-android.sh.
#   DEVKITPRO=/opt/devkitpro CLANG=.../clang++ scripts/build-switch.sh [--refresh]
# The Android tree is copied to build/switch/tree and built from there, so work in
# progress on it does not change a Switch build; --refresh takes a new copy.
# NX_REGION=NPUB30127 builds another edition, build/switch-NPUB30127/sonic4-game-NPUB30127.nro, from
# tools/regions/game_code.py --android --region NPUB30127 --out build/android-aot-NPUB30127 (docs/REGIONS.md).
set -euo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${DEVKITPRO:?set DEVKITPRO to the devkitPro folder}" "${CLANG:=clang++}"
shared="$repo/build/switch"      # the driver and glslang
out="$shared${NX_REGION:+-$NX_REGION}"
tools="$repo/runtime/switch"; ppu="$repo/build/android-aot/ppu-gen/boot"; spu="$repo/build/android-aot/spu/aot"
[[ -z "${NX_REGION:-}" ]] || { ppu="$repo/build/android-aot-$NX_REGION/boot"; spu="$repo/build/android-aot-$NX_REGION/spu/aot"; }
tree="$out/tree"
mkdir -p "$out"
if [[ "${1:-}" == --refresh || ! -d "$tree/android" ]]; then
    mkdir -p "$tree"
    rsync -a --delete --exclude tests --exclude __pycache__ --exclude .git "$repo/runtime/android/ps3-native/" "$tree/android/"
    rsync -a --delete "$repo/runtime/common/" "$tree/common/"
    rsync -a --delete "$ppu/" "$tree/ppu/"
    rsync -a --delete "$spu/" "$tree/spu/"
    (cd "$tree" && find . -type f ! -name SOURCE -print0 | sort -z | xargs -0 sha256sum | sha256sum) > "$out/SOURCE"
    echo "$(git -C "$repo" rev-parse HEAD) + working tree" >> "$out/SOURCE"
fi
common="$tree/common"; profile="${NX_PROFDATA:-$repo/runtime/switch/switch.profdata}"
if [[ -n "${NX_REGION:-}" ]]; then
    move=(python3 -B "$repo/tools/regions/region_sources.py" --map "$repo/runtime/regions/$NX_REGION.json")
    "${move[@]}" --tree "$tree/common" --out "$out/region/common"; common="$out/region/common"
    "${move[@]}" --switch "$repo/runtime/switch" --out "$out/region/switch"; tools="$out/region/switch"
    profdata="$(dirname "$CLANG")/llvm-profdata"        # the counts go by the name of the function
    "$profdata" merge -text "$profile" -o "$out/region/eu.proftext"
    "${move[@]}" --profile "$out/region/eu.proftext" --out "$out/region/region.proftext"
    profile="$out/region/switch.profdata"; "$profdata" merge "$out/region/region.proftext" -o "$profile"
fi
# PPU functions with real arguments need the game's own program; NX_NATIVE=0 builds without.
elf="$out/game/self/EU_Retail.ELF"
[[ -z "${NX_NATIVE:-}" && -f "$elf" ]] && NX_NATIVE="$elf"
[[ "${NX_NATIVE:-}" == 0 ]] && NX_NATIVE=
gpu=()      # with the driver (build-switch-nvk.sh) and glslang for Switch there is also a game with a picture
nvk="$shared/nvk/mesa/builddir-switch/src/nouveau/vulkan"
[[ -f "$nvk/libvulkan.a" && -d "$shared/glslang/install" ]] && gpu=(--nvk "$nvk" --glslang "$shared/glslang/install")
export DEVKITPRO DEVKITA64="$DEVKITPRO/devkitA64"
online=()   # results and the Leaderboards menu; NX_ONLINE=0 builds without
[[ "${NX_ONLINE:-1}" == 0 ]] || { "$repo/scripts/build-switch-online.sh" "$out/online"; online=(--online "$out/online"); }
python3 "$tools/configure.py" --tree "$tree/android" --common "$common" --ppu "$tree/ppu" \
    --spu "$tree/spu" --repo "$repo" ${NX_REGION:+--title "$NX_REGION"} --dkp "$DEVKITPRO" --clang "$CLANG" --out "$out" --aot="${NX_AOT:--O2}" --cflags="${NX_CFLAGS:-}" --registers="${NX_REGISTERS:-1}" --profile "$profile" ${NX_NATIVE:+--native-ppu "$NX_NATIVE"} ${NX_CONFIGURE:-} "${online[@]}" "${gpu[@]}"
ninja -C "$out" ${NINJA_ARGS:-}
[[ -z "${NX_REGION:-}" || ! -f "$out/sonic4-game.nro" ]] || mv "$out/sonic4-game.nro" "$out/sonic4-game-$NX_REGION.nro"
sha256sum "$out"/*.nro
