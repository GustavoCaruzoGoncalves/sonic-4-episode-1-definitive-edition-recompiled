#!/usr/bin/env bash
# The online client as one object for the game on the Switch: build/switch/online/bridge.o, and
# the C library it speaks to (glc_abi.o). Called by build-switch.sh; needs Rust with the target
# aarch64-unknown-linux-gnu and devkitA64 (DEVKITPRO).
# The graphics driver in the game already has a Rust library inside. So this one is joined into
# a single object in which only the s4on_ functions can be seen from outside.
set -euo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${DEVKITPRO:?set DEVKITPRO to the devkitPro folder}"
out="${1:-$repo/build/switch/online}"
native="$repo/launcher/switch/native"
bin="$DEVKITPRO/devkitA64/bin/aarch64-none-elf-"
mkdir -p "$out"
common="-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -O2 -g1 -fPIE -ftls-model=local-exec -ffunction-sections -fdata-sections -D__SWITCH__ -D_GNU_SOURCE"

export CC_aarch64_unknown_linux_gnu="${bin}gcc" AR_aarch64_unknown_linux_gnu="${bin}ar" CRATE_CC_NO_DEFAULTS=1
export CFLAGS_aarch64_unknown_linux_gnu="$common -isystem $DEVKITPRO/libnx/include"
export RUSTFLAGS="--cfg switch" CARGO_TARGET_DIR="$out/target" CARGO_PROFILE_RELEASE_LTO=off
cargo rustc --release --lib --crate-type staticlib --target aarch64-unknown-linux-gnu \
    --manifest-path "$repo/online-client/game-bridge/Cargo.toml"

names=($(grep -oE '\bs4on_[a-z_]+\(' "$repo"/online-client/game-bridge/include/*.h | sed -E 's/.*:?s4on_//; s/\($//' | sort -u))
"${bin}objcopy" --redefine-syms="$native/glc_symbols.txt" "$out/target/aarch64-unknown-linux-gnu/release/libsonic4_online.a" "$out/librust.a"
"${bin}ld" -r --gc-sections --force-group-allocation "${names[@]/#/--undefined=s4on_}" "$out/librust.a" -o "$out/whole.o"
"${bin}objcopy" "${names[@]/#/--keep-global-symbol=s4on_}" "$out/whole.o" "$out/bridge.o"

# shellcheck disable=SC2086
"${bin}gcc" $common -std=gnu17 -Wall -Wextra -DNXL_BUILT="$(git -C "$repo" log -1 --format=%ct)" ${NX_APP_ROOT:+-DNX_APP_ROOT=\"$NX_APP_ROOT\"} \
    -I"$native" -isystem "$DEVKITPRO/libnx/include" -isystem "$DEVKITPRO/portlibs/switch/include" -c "$native/glc_abi.c" -o "$out/glc_abi.o"
