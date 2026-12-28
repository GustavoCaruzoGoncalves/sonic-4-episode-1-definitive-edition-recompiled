#!/usr/bin/env bash
# Build sonic4-vulkan.nro. Needs DEVKITPRO, glslangValidator, the Vulkan headers and the
# driver from scripts/build-switch-nvk.sh.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"; repo="$here/../../.."
dkp="${DEVKITPRO:?set DEVKITPRO to the devkitPro folder}"; out="$repo/build/switch/vulkan-probe"; sw="$repo/runtime/switch"
nvk="$repo/build/switch/nvk/mesa/builddir-switch/src/nouveau/vulkan"
mkdir -p "$out"; bin="$dkp/devkitA64/bin/aarch64-none-elf-"
for s in vert frag; do glslangValidator -V --vn quad_$s "$here/source/quad.$s" -o "$out/quad.$s.h" >/dev/null; done
mkdir -p "$out/vk"; ln -sfn /usr/include/vulkan "$out/vk/vulkan"; [[ -d /usr/include/vk_video ]] && ln -sfn /usr/include/vk_video "$out/vk/vk_video"
arch=(-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -O2 -g1 -D__SWITCH__ -D_GNU_SOURCE -ffunction-sections -fdata-sections)
inc=(-I"$sw/include" -I"$sw/src" -I"$sw/dev" -I"$out" -isystem "$out/vk" -isystem "$dkp/libnx/include" -isystem "$dkp/portlibs/switch/include")
for f in src/nx_log.c src/nx_posix.c src/nx_threads.c src/nx_crash.c src/nx_exception.s dev/nx_devlink.c dev/nx_devinfo.c; do "${bin}gcc" "${arch[@]}" -std=gnu17 -w "${inc[@]}" -c "$sw/$f" -o "$out/$(basename "$f").o"; done
"${bin}gcc" "${arch[@]}" -c "$here/source/elf_stubs.c" -o "$out/elf_stubs.o"
"${bin}g++" "${arch[@]}" -std=gnu++20 -Wall -Wno-missing-field-initializers "${inc[@]}" -c "$here/source/main.cpp" -o "$out/main.o"
"${bin}g++" "${arch[@]}" -specs="$dkp/libnx/switch.specs" -Wl,--gc-sections $(printf -- '-Wl,--wrap=%s ' pthread_attr_setstacksize pthread_create exit _exit _Exit abort rename) \
    "$out"/*.o -o "$out/sonic4-vulkan.elf" -L"$nvk" -L"$dkp/portlibs/switch/lib" -L"$dkp/libnx/lib" -Wl,--start-group -lvulkan -lexpat -lzstd -lz -lnx -lstdc++ -lm -Wl,--end-group
"$dkp/tools/bin/nacptool" --create "Sonic 4 Vulkan Probe" "Sonic 4 Recompiled" 0.1.0 "$out/p.nacp"
"$dkp/tools/bin/elf2nro" "$out/sonic4-vulkan.elf" "$out/sonic4-vulkan.nro" --icon="$dkp/libnx/default_icon.jpg" --nacp="$out/p.nacp"
sha256sum "$out/sonic4-vulkan.nro"
