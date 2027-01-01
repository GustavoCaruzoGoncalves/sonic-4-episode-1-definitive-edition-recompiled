#!/usr/bin/env bash
# Build the launcher for the Switch: build/switch-launcher/sonic4-launcher.nro.
# Needs Rust with the target aarch64-unknown-linux-gnu, and devkitA64 with libnx and the
# portlibs switch-mesa and switch-libdrm_nouveau (DEVKITPRO, or a copy in
# build/switch-launcher/devkitpro). docs/nintendo-switch/LAUNCHER.md explains the parts.
# NX_TEST_USER=<name of a user of the console> makes a build for automatic tests: it opens with
# that user and never asks. Without it, the launcher asks, and only such a build can be packaged.
set -euo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
out="${NX_LAUNCHER_OUT:-$repo/build/switch-launcher}"
root="${NX_APP_ROOT:-/switch/sonic4-probe}"     # its folder on the card; the game must be built for the same one
export NX_APP_ROOT="$root" NX_NO_CACHE="$root/game/no-cache/off"
src="$repo/launcher/switch/native"
game="$repo/runtime/switch"
[[ -n "${DEVKITPRO:-}" ]] || DEVKITPRO="$repo/build/switch-launcher/devkitpro"
bin="$DEVKITPRO/devkitA64/bin/aarch64-none-elf-"
[[ -x "${bin}gcc" ]] || { echo "no devkitA64 in $DEVKITPRO" >&2; exit 1; }
export DEVKITPRO
mkdir -p "$out/obj"
test_user=""; [[ -z "${NX_TEST_USER:-}" ]] || test_user="-DNXL_TEST_USER=\"$NX_TEST_USER\""
[[ "${NX_TEST_USER:-}" != *[[:space:]\"]* ]] || { echo "NX_TEST_USER: a name without spaces or quotes" >&2; exit 1; }
arch="-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft"
inc="-I$src -I$repo/runtime/common/controls -I$game/controls -I$game/src -I$game/dev -I$game/include -isystem $DEVKITPRO/libnx/include -isystem $DEVKITPRO/portlibs/switch/include"
common="$arch -O2 -g1 -fPIE -ftls-model=local-exec -ffunction-sections -fdata-sections -D__SWITCH__ -D_GNU_SOURCE -DNX_APP_ROOT=\"$root\""

export CC_aarch64_unknown_linux_gnu="${bin}gcc" AR_aarch64_unknown_linux_gnu="${bin}ar" CRATE_CC_NO_DEFAULTS=1
export CFLAGS_aarch64_unknown_linux_gnu="$common -isystem $DEVKITPRO/libnx/include"
export RUSTFLAGS="--cfg switch" CARGO_TARGET_DIR="$out/target"
# Only a static library is needed. A dependency (sevenz-rust2) also makes a shared one of itself,
# which nothing uses and the linker of this computer cannot make.
cat > "$out/no-link.sh" <<'E'
#!/bin/sh
while [ $# -gt 1 ]; do [ "$1" = -o ] && : > "$2"; shift; done
E
chmod +x "$out/no-link.sh"
export CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER="$out/no-link.sh"
cargo build --release --target aarch64-unknown-linux-gnu --manifest-path "$repo/launcher/switch/host/Cargo.toml"

# Rust speaks to a C library with Linux's numbers; glc_abi.c is that library.
"${bin}objcopy" --redefine-syms="$src/glc_symbols.txt" \
    "$out/target/aarch64-unknown-linux-gnu/release/libsonic4_launcher_switch.a" "$out/obj/librust.a"

objects=()
compile() {  # source, extra flags
    local o="$out/obj/$(basename "$1").o"
    # shellcheck disable=SC2086
    "${bin}gcc" $common $inc ${2:-} -c "$1" -o "$o"
    objects+=("$o")
}
for f in glc_abi nxl_glue nxl_host; do compile "$src/$f.c" "-std=gnu17 -Wall -Wextra -DNXL_BUILT=$(date +%s) $test_user"; done
for f in src/nx_posix.c src/nx_crash.c dev/nx_devlink.c dev/nx_devinfo.c dev/nx_virtual_pads.c; do compile "$game/$f" "-std=gnu17 -w -include $game/include/nx_compat.h"; done
compile "$game/src/nx_exception.s"
# The game's exit code also saves its measurements. The launcher has none: an empty function for
# each "void nx_name(void)" of the game's headers, used only where nothing else defines it.
sed -nE 's/^[[:space:]]*void[[:space:]]+(nx_[a-z0-9_]+)\(void\);.*/__attribute__((weak)) void \1(void) {}/p' \
    "$game/src/nx_platform.h" "$game/dev/nx_devlink.h" "$game/src/nx_posix.c" | sort -u > "$out/obj/nxl_none.c"
compile "$out/obj/nxl_none.c"

wraps=(pthread_create exit _exit _Exit abort rename)
# shellcheck disable=SC2086
"${bin}g++" $arch -fPIE -specs="$DEVKITPRO/libnx/switch.specs" -Wl,--gc-sections -Wl,-Map,"$out/launcher.map" "${wraps[@]/#/-Wl,--wrap=}" \
    "${objects[@]}" "$out/obj/librust.a" -L"$DEVKITPRO/portlibs/switch/lib" -L"$DEVKITPRO/libnx/lib" \
    -lEGL -lGLESv2 -lglapi -ldrm_nouveau -lz -lnx -lm -o "$out/sonic4-launcher.elf"

version="$(sed -n 's/^version = "\(.*\)"/\1/p' "$repo/launcher/Cargo.toml" | head -1)"
"$DEVKITPRO/tools/bin/nacptool" --create "Sonic 4 Launcher" "Sonic 4 Recompiled" "$version" "$out/launcher.nacp"
"$DEVKITPRO/tools/bin/elf2nro" "$out/sonic4-launcher.elf" "$out/sonic4-launcher.nro" \
    --icon="$repo/launcher/assets/branding/app-icon-switch.jpg" --nacp="$out/launcher.nacp"
ls -l "$out/sonic4-launcher.nro"
