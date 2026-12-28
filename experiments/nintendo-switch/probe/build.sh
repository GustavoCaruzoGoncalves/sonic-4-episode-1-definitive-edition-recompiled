#!/usr/bin/env bash
# Build sonic4-probe.nro. Needs devkitA64, libnx and switch-tools (DEVKITPRO).
#   DEVKITPRO=/opt/devkitpro ./build.sh [OUTPUT_DIR]
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
dkp="${DEVKITPRO:?set DEVKITPRO to the devkitPro folder}"
out="${1:-$here/../../../build/switch-probe}"
version=0.1.0
mkdir -p "$out"
export DEVKITPRO="$dkp" DEVKITA64="$dkp/devkitA64"
arch=(-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE)
"$DEVKITA64/bin/aarch64-none-elf-g++" "${arch[@]}" -std=gnu++20 -O2 -g -Wall -Wextra -D__SWITCH__ \
    -isystem "$dkp/libnx/include" "$here/source/main.cpp" -o "$out/sonic4-probe.elf" \
    -specs="$dkp/libnx/switch.specs" -L"$dkp/libnx/lib" -lnx -lm
"$dkp/tools/bin/nacptool" --create "Sonic 4 Switch Probe" "Sonic 4 Recompiled" "$version" "$out/sonic4-probe.nacp"
"$dkp/tools/bin/elf2nro" "$out/sonic4-probe.elf" "$out/sonic4-probe.nro" \
    --icon="$dkp/libnx/default_icon.jpg" --nacp="$out/sonic4-probe.nacp"
sha256sum "$out/sonic4-probe.nro"
