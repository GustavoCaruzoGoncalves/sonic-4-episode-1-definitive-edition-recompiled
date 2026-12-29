#!/usr/bin/env bash
# The fragment shaders of the Android build must not copy their inputs through
# a struct: Adreno 619 and 710 then read a wrong FragCoord.w and the scenery is
# about three times too dark. Needs g++, glslang (headers and static libraries)
# and spirv-tools.
#
#   run.sh [DIR WITH .ps.hlsl FILES]
#
# GLSLANG_PREFIX: a glslang install without its optimizer, as in the Android build
# (ENABLE_OPT=OFF); the default, /usr, may have it and then proves less.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
native="$here/../.."
root="$native/../../.."
prefix="${GLSLANG_PREFIX:-/usr}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
libs=()
for name in glslang glslang-default-resource-limits MachineIndependent GenericCodeGen OSDependent SPIRV SPIRV-Tools-opt SPIRV-Tools; do
    lib="$(find "$prefix/lib" -maxdepth 2 -name "lib$name.a" 2>/dev/null | head -1)"
    [[ -z "$lib" ]] || libs+=("$lib")
done
g++ -O1 -w -DPS3RECOMP_HAVE_SPIRV_TRANSLATION=1 -DPS3RECOMP_TEST_SPIRV_INLINE=1 \
    -I"$prefix/include" -I"$native/external/ps3recomp/libs/video" -I"$native/external/ps3recomp/include" \
    -I"$root/runtime/common/graphics_settings" "$here/test_shader_inline.cpp" -o "$work/test" \
    -Wl,--start-group "${libs[@]}" -Wl,--end-group -lpthread
"$work/test" "$work" "$here"/*.ps.hlsl ${1:+"$1"/*.ps.hlsl}
for spv in "$work"/*.spv; do
    spirv-val --target-env vulkan1.0 "$spv"
done
echo "shader inline: all good"
