#!/usr/bin/env bash
# Cross-build the Windows runtime (ps3-native-module.exe) on Linux.
# Same steps and options as runtime/windows/build_runtime.ps1, which needs Windows.
#
#   scripts/build-windows-runtime.sh [--elf EBOOT.elf] [--region ID] [--build-dir DIR] [--jobs N]
#
# --region: another edition, NPUB30127 (US), NPJB00035 (Japan) or NPHB00187 (Asia), with its own --elf (docs/REGIONS.md).
# Needs clang, lld-link and llvm-rc, plus a tools folder (TOOLS_DIR) with msvc/, windows-sdk/,
# vulkan-sdk/, glslang-src/ and SDL2-2.32.8/ (or SDL2_SOURCE). CLANG and CLANG_INCLUDE choose the compiler.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TOOLS_DIR="${TOOLS_DIR:-$REPO_DIR/../tools}"
BUILD_DIR=""
REGION=""
ELF="${XDG_DATA_HOME:-$HOME/.local/share}/Sonic4Recomp/Games/NPEB00153/Prepared/self/EU_Retail.ELF"
JOBS="$(nproc)"
while [[ $# -gt 0 ]]; do
    case "$1" in
        --elf) GIVEN_ELF="$2"; shift 2 ;;
        --region) REGION="$2"; ELF=""; shift 2 ;;
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --jobs) JOBS="$2"; shift 2 ;;
        *) echo "Unknown option: $1" >&2; exit 2 ;;
    esac
done
BUILD_DIR="${BUILD_DIR:-$REPO_DIR/build/win-runtime${REGION:+-$REGION}}"
ELF="${GIVEN_ELF:-$ELF}"

die() { echo "ERROR: $*" >&2; exit 1; }
newest() { ls -d "$@" 2>/dev/null | sort -V | tail -1; }
TOOLS_DIR="$(cd "$TOOLS_DIR" && pwd)" || die "tools folder not found (set TOOLS_DIR)"
MSVC="$(newest "$TOOLS_DIR"/msvc/14.*)"
SDK_INC="$(newest "$TOOLS_DIR"/windows-sdk/Include/10.*)"
SDK_LIB="$(newest "$TOOLS_DIR"/windows-sdk/Lib/10.*)"
VULKAN_SDK="${VULKAN_SDK:-$(newest "$TOOLS_DIR"/vulkan-sdk/1.*)}"
export VULKAN_SDK PYTHONDONTWRITEBYTECODE=1
CLANG="${CLANG:-$(newest "$HOME"/Android/Sdk/ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin/clang)}"
[[ -x "$CLANG" ]] || CLANG="$(command -v clang)" || die "clang not found (set CLANG)"
LLD="$(command -v lld-link)" || die "lld-link not found"
[[ -d "$MSVC/include" && -d "$SDK_INC/um" && -d "$SDK_LIB/um/x64" ]] || die "MSVC or Windows SDK missing in $TOOLS_DIR"
[[ -f "$VULKAN_SDK/Include/vulkan/vulkan.h" ]] || die "Vulkan SDK for Windows missing in $TOOLS_DIR"
SDL2_SOURCE="${SDL2_SOURCE:-$TOOLS_DIR/SDL2-2.32.8}"
[[ -f "$SDL2_SOURCE/include/SDL.h" ]] || die "SDL 2 source tree not found (set SDL2_SOURCE)"
[[ -f "$ELF" ]] || die "game ELF not found: $ELF"

NATIVE="$REPO_DIR/runtime/windows/ps3-native"
mkdir -p "$BUILD_DIR"
BUILD_DIR="$(cd "$BUILD_DIR" && pwd)"

echo "== Code recompiled from the game"
python3 "$REPO_DIR/tools/regions/game_code.py" --elf "$ELF" --out "$BUILD_DIR" ${REGION:+--region "$REGION"}

echo "== Compiler for Windows"
SYS="$BUILD_DIR/sysroot"
if [[ ! -f "$SYS/ready" ]]; then
    rm -rf "$SYS"
    mkdir -p "$SYS/res"
    # Windows headers and libraries are included with any letter case; Linux needs a link for each.
    python3 - "$SDK_INC" "$SDK_LIB" "$SYS" "$NATIVE" <<'PY'
import os, re, sys
inc, lib, out, native = sys.argv[1:]
def link(src, dst):
    for root, _, files in os.walk(src):
        rel = os.path.relpath(root, src)
        for base in {rel, rel.lower()}:
            folder = os.path.join(dst, base)
            os.makedirs(folder, exist_ok=True)
            for name in files:
                for n in {name, name.lower()}:
                    if not os.path.lexists(os.path.join(folder, n)):
                        os.symlink(os.path.join(root, name), os.path.join(folder, n))
for d in ("um", "shared", "ucrt"):
    link(f"{inc}/{d}", f"{out}/inc/{d}")
for d in ("um", "ucrt"):
    link(f"{lib}/{d}/x64", f"{out}/lib/{d}")
names = set()
for top in (f"{out}/inc", native):
    for root, _, files in os.walk(top):
        for x in files:
            if x.lower().endswith((".h", ".hpp", ".inl", ".c", ".cpp")):
                text = open(os.path.join(root, x), "rb").read()
                names |= {m.decode("latin1").replace("\\", "/") for m in re.findall(rb'#\s*include\s*[<"]([^>"]+)[>"]', text)}
for d in ("um", "shared", "ucrt"):
    for n in names:
        p, q = (os.path.join(out, "inc", d, x) for x in (n, n.lower()))
        if n != n.lower() and os.path.exists(q) and not os.path.lexists(p):
            os.makedirs(os.path.dirname(p), exist_ok=True)
            os.symlink(os.path.realpath(q), p)
PY
    cp -rL "${CLANG_INCLUDE:-$("$CLANG" -print-resource-dir)/include}" "$SYS/res/include"
    # The Android NDK ships its own stdatomic.h, which only works on Android.
    if ! grep -qs "__CLANG_STDATOMIC_H" "$SYS/res/include/stdatomic.h"; then
        cp "$(newest /usr/lib/llvm-*/lib/clang/*/include/stdatomic.h)" "$SYS/res/include/" || die "stdatomic.h of clang not found"
    fi
    ln -sfn "$CLANG" "$SYS/clang-cl"
    touch "$SYS/ready"
fi
cat > "$SYS/toolchain.cmake" <<EOF
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
set(CMAKE_C_COMPILER $SYS/clang-cl)
set(CMAKE_CXX_COMPILER $SYS/clang-cl)
set(CMAKE_LINKER $LLD)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "")
set(F "--target=x86_64-pc-windows-msvc -resource-dir=$SYS/res /imsvc $MSVC/include /imsvc $SYS/inc/ucrt /imsvc $SYS/inc/um /imsvc $SYS/inc/shared")
set(CMAKE_C_FLAGS_INIT "\${F}")
set(CMAKE_CXX_FLAGS_INIT "\${F}")
set(CMAKE_ASM_FLAGS_INIT "\${F}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "/libpath:$MSVC/lib/x64 /libpath:$SYS/lib/um /libpath:$SYS/lib/ucrt /manifest:no")
EOF
if [[ ! -d "$SYS/glslang/lib/cmake/glslang" ]]; then
    cmake -G Ninja -S "$TOOLS_DIR/glslang-src" -B "$SYS/glslang-build" -DCMAKE_TOOLCHAIN_FILE="$SYS/toolchain.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$SYS/glslang" -DENABLE_OPT=OFF -DENABLE_GLSLANG_BINARIES=OFF \
        -DGLSLANG_TESTS=OFF -DBUILD_EXTERNAL=OFF -DENABLE_PCH=OFF -DGLSLANG_ENABLE_INSTALL=ON > "$SYS/glslang.log"
    ninja -C "$SYS/glslang-build" -j "$JOBS" install >> "$SYS/glslang.log"
fi

echo "== Native build"
cmake -G Ninja -S "$NATIVE" -B "$BUILD_DIR/native" -DCMAKE_TOOLCHAIN_FILE="$SYS/toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
    -DPS3RECOMP_RSX_VULKAN=ON -DPS3RECOMP_RSX_OPENGL=ON -DPS3RECOMP_ATRAC_LGPL=OFF \
    -DPS3RECOMP_FIBER_BACKEND=ucontext -DPS3RECOMP_BUILD_TESTS=OFF \
    -DPS3RECOMP_VULKAN_INCLUDE_DIR="$VULKAN_SDK/Include" -Dglslang_DIR="$SYS/glslang/lib/cmake/glslang" \
    -DSONIC4_SDL2_SOURCE="$SDL2_SOURCE" ${REGION:+-DSONIC4_REGION_MAP="$REPO_DIR/runtime/regions/$REGION.json"} \
    -DPS3_NATIVE_RECOMP_DIR="$BUILD_DIR/boot" -DPS3_NATIVE_SPU_DIR="$BUILD_DIR/spu/aot"
ninja -C "$BUILD_DIR/native" -j "$JOBS" ps3-native-module

mkdir -p "$BUILD_DIR/out"
cp -f "$BUILD_DIR/native/ps3-native-module.exe" "$VULKAN_SDK/Bin/spirv-cross-c-shared.dll" "$BUILD_DIR/out/"
echo "== Done"
sha256sum "$BUILD_DIR/out/ps3-native-module.exe"
