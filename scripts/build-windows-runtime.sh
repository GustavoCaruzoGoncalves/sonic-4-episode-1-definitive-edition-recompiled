#!/usr/bin/env bash
# Cross-build the Windows runtime (ps3-native-module.exe) on Linux.
# Same steps and options as runtime/windows/build_runtime.ps1, which needs Windows.
#
#   scripts/build-windows-runtime.sh [--elf EBOOT.elf] [--build-dir DIR] [--jobs N]
#
# Needs clang, lld-link and llvm-rc, plus a tools folder (TOOLS_DIR) with msvc/, windows-sdk/,
# vulkan-sdk/, glslang-src/ and SDL2-2.32.8/ (or SDL2_SOURCE). CLANG and CLANG_INCLUDE choose the compiler.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TOOLS_DIR="${TOOLS_DIR:-$REPO_DIR/../tools}"
BUILD_DIR="$REPO_DIR/build/win-runtime"
ELF="${XDG_DATA_HOME:-$HOME/.local/share}/Sonic4Recomp/Games/NPEB00153/Prepared/self/EU_Retail.ELF"
JOBS="$(nproc)"
while [[ $# -gt 0 ]]; do
    case "$1" in
        --elf) ELF="$2"; shift 2 ;;
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --jobs) JOBS="$2"; shift 2 ;;
        *) echo "Unknown option: $1" >&2; exit 2 ;;
    esac
done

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
python3 - "$REPO_DIR" "$BUILD_DIR" "$ELF" <<'PY'
import hashlib, json, os, pathlib, shutil, subprocess, sys
repo, build, elf = map(pathlib.Path, sys.argv[1:])
native = repo / "runtime/windows/ps3-native"
want = json.loads((repo / "runtime/windows/sonic4/expected_hashes.json").read_text())

def check(folder, group):
    # The recorded hashes come from Windows, where text files end lines with CRLF.
    for name, expected in want[group].items():
        data = (folder / name).read_bytes().replace(b"\r\n", b"\n")
        if expected not in (hashlib.sha256(d).hexdigest() for d in (data, data.replace(b"\n", b"\r\n"))):
            sys.exit(f"ERROR: {group}/{name} does not match the tested build")
    print(f"  ok  {group}")

data = elf.read_bytes()
if hashlib.sha256(data).hexdigest() != want["elf_sha256"]:
    sys.exit("ERROR: this is not the EU 1.00 game ELF")
cache = build / "ppu-cache"
code = subprocess.run([sys.executable, native / "src/ps3native/cli.py", "prepare", elf, "--cache", cache],
                      stdout=subprocess.DEVNULL).returncode
if code not in (0, 3):  # 3: code generated, native build still pending
    sys.exit(f"ERROR: ps3-native prepare failed ({code})")
gen = next(d for d in cache.iterdir() if (d / "ppu_recomp.c").exists()
           and json.loads((d / "receipt.json").read_text())["key"]["input_sha256"] == want["elf_sha256"])
check(gen, "ppu")
sys.path.insert(0, str(native / "src"))
from ps3native.boot_subset import select_boot
s = json.loads((repo / "runtime/windows/sonic4/boot_selection.json").read_text())
select_boot(str(gen), s["entry"], limit=len(s["selected"]), seeds=s["selected"])
check(gen / "boot", "boot")

spu, image = build / "spu", want["spu_image"]
shutil.rmtree(spu, ignore_errors=True)
spu.mkdir()
part = data[image["offset"]:image["offset"] + image["size"]]
if hashlib.sha256(part).hexdigest() != image["sha256"]:
    sys.exit("ERROR: SPU image does not match")
(spu / "cri_sr.elf").write_bytes(part)
subprocess.run([sys.executable, native / "external/ps3recomp/tools/build_spu_workloads.py", "--input", spu / "cri_sr.elf",
                "--lifted", spu / "aot", "--out", spu / "aot/spu_workloads.c",
                "--register-fn", "cri_spu_register", "--constructor"], check=True, stdout=subprocess.DEVNULL)
check(spu / "aot", "spu")
link = build / "boot"
if link.is_symlink():
    link.unlink()
os.symlink(gen / "boot", link)
PY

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
    -DSONIC4_SDL2_SOURCE="$SDL2_SOURCE" \
    -DPS3_NATIVE_RECOMP_DIR="$BUILD_DIR/boot" -DPS3_NATIVE_SPU_DIR="$BUILD_DIR/spu/aot"
ninja -C "$BUILD_DIR/native" -j "$JOBS" ps3-native-module

mkdir -p "$BUILD_DIR/out"
cp -f "$BUILD_DIR/native/ps3-native-module.exe" "$VULKAN_SDK/Bin/spirv-cross-c-shared.dll" "$BUILD_DIR/out/"
echo "== Done"
sha256sum "$BUILD_DIR/out/ps3-native-module.exe"
