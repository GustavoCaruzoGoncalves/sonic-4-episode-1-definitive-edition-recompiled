#!/usr/bin/env bash
# Build the Switch target (runtime/switch). Needs devkitA64 with libnx and the SDL2
# portlib (DEVKITPRO), Clang 18 or later (CLANG) and the AOT output of build-android.sh.
#   DEVKITPRO=/opt/devkitpro CLANG=.../clang++ scripts/build-switch.sh [--refresh]
# The Android tree is copied to build/switch/tree and built from there, so work in
# progress on it does not change a Switch build; --refresh takes a new copy.
set -euo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${DEVKITPRO:?set DEVKITPRO to the devkitPro folder}" "${CLANG:=clang++}"
out="$repo/build/switch"
tree="$out/tree"
mkdir -p "$out"
if [[ "${1:-}" == --refresh || ! -d "$tree/android" ]]; then
    mkdir -p "$tree"
    rsync -a --delete --exclude tests --exclude __pycache__ --exclude .git "$repo/runtime/android/ps3-native/" "$tree/android/"
    rsync -a --delete "$repo/runtime/common/" "$tree/common/"
    rsync -a --delete "$repo/build/android-aot/ppu-gen/boot/" "$tree/ppu/"
    rsync -a --delete "$repo/build/android-aot/spu/aot/" "$tree/spu/"
    (cd "$tree" && find . -type f ! -name SOURCE -print0 | sort -z | xargs -0 sha256sum | sha256sum) > "$out/SOURCE"
    echo "$(git -C "$repo" rev-parse HEAD) + working tree" >> "$out/SOURCE"
fi
# PPU functions with real arguments need the game's own program; NX_NATIVE=0 builds without.
elf="$out/game/self/EU_Retail.ELF"
[[ -z "${NX_NATIVE:-}" && -f "$elf" ]] && NX_NATIVE="$elf"
[[ "${NX_NATIVE:-}" == 0 ]] && NX_NATIVE=
gpu=()      # with the driver (build-switch-nvk.sh) and glslang for Switch there is also a game with a picture
nvk="$out/nvk/mesa/builddir-switch/src/nouveau/vulkan"
[[ -f "$nvk/libvulkan.a" && -d "$out/glslang/install" ]] && gpu=(--nvk "$nvk" --glslang "$out/glslang/install")
export DEVKITPRO DEVKITA64="$DEVKITPRO/devkitA64"
online=()   # results and the Leaderboards menu; NX_ONLINE=0 builds without
[[ "${NX_ONLINE:-1}" == 0 ]] || { "$repo/scripts/build-switch-online.sh" "$out/online"; online=(--online "$out/online"); }
python3 "$repo/runtime/switch/configure.py" --tree "$tree/android" --common "$tree/common" --ppu "$tree/ppu" \
    --spu "$tree/spu" --dkp "$DEVKITPRO" --clang "$CLANG" --out "$out" --aot="${NX_AOT:--O2}" --cflags="${NX_CFLAGS:-}" --registers="${NX_REGISTERS:-1}" --profile "${NX_PROFDATA:-$repo/runtime/switch/switch.profdata}" ${NX_NATIVE:+--native-ppu "$NX_NATIVE"} ${NX_CONFIGURE:-} "${online[@]}" "${gpu[@]}"
ninja -C "$out" ${NINJA_ARGS:-}
sha256sum "$out"/*.nro
