#!/usr/bin/env bash
# build-linux.sh -- Build Sonic 4 Episode I Recompiled runtime (and optional launcher) for Linux
#
# Usage:
#   ./scripts/build-linux.sh [OPTIONS]
#
# Options:
#   --elf PATH            Path to decrypted EU_Retail.ELF (runs PPU+SPU AOT generation if needed)
#   --region ID           Another edition: NPUB30127 (US), NPJB00035 (Japan) or NPHB00187 (Asia); needs --elf of that edition
#   --aot-dir DIR         Existing AOT directory containing ppu-gen/boot and spu/aot-all (default: build/linux-aot)
#   --regen-aot           Force regenerating PPU/SPU AOT from --elf even if --aot-dir already exists
#   --no-aot              Build only libps3recomp_runtime.a (no PPU/SPU AOT required; CI smoke mode)
#   --build-dir DIR       CMake build directory (default: build/linux-runtime-aot, or build/linux-runtime with --no-aot)
#   --config CFG          CMake build type: Release or Debug (default: Release)
#   --jobs N              Parallel compile jobs (default: nproc)
#   --with-launcher       Also build the Rust egui launcher (release) and copy ps3-native to Runtime/
#   --help                Show this help message

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NATIVE_DIR="$REPO_DIR/runtime/linux/ps3-native"
PS3RECOMP_DIR="$NATIVE_DIR/external/ps3recomp"
BOOT_SELECTION="$REPO_DIR/runtime/windows/sonic4/boot_selection.json"
EXPECTED_HASHES="$REPO_DIR/runtime/windows/sonic4/expected_hashes.json"

AOT_DIR="${AOT_DIR:-}"
REGION=""
REGION_MAP=""
BUILD_DIR="${BUILD_DIR:-}"
CONFIG="${CONFIG:-Release}"
JOBS="${JOBS:-$(nproc)}"
ELF_PATH=""
REGEN_AOT=false
NO_AOT=false
WITH_LAUNCHER=false

usage() {
    sed -n '2,18p' "${BASH_SOURCE[0]}" | sed 's/^# \?//'
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --elf)           ELF_PATH="$2"; shift 2 ;;
        --region)        REGION="$2"; shift 2 ;;
        --aot-dir)       AOT_DIR="$2"; shift 2 ;;
        --regen-aot)     REGEN_AOT=true; shift ;;
        --no-aot)        NO_AOT=true; shift ;;
        --build-dir)     BUILD_DIR="$2"; shift 2 ;;
        --config)        CONFIG="$2"; shift 2 ;;
        --jobs)          JOBS="$2"; shift 2 ;;
        --with-launcher) WITH_LAUNCHER=true; shift ;;
        -h|--help)       usage; exit 0 ;;
        *) echo "ERROR: Unknown option: $1" >&2; usage >&2; exit 1 ;;
    esac
done

if [[ -n "$REGION" ]]; then
    REGION_MAP="$REPO_DIR/runtime/regions/$REGION.json"
    [[ -f "$REGION_MAP" ]] || { echo "ERROR: no address map for $REGION in runtime/regions" >&2; exit 1; }
    [[ "$WITH_LAUNCHER" == false ]] || { echo "ERROR: --with-launcher goes with the EU build" >&2; exit 1; }
    BUILD_DIR="${BUILD_DIR:-$REPO_DIR/build/linux-runtime-$REGION}"
    EXPECTED_HASHES="$REGION_MAP"
fi
AOT_DIR="${AOT_DIR:-$REPO_DIR/build/linux-aot${REGION:+-$REGION}}"

if [[ -z "$BUILD_DIR" ]]; then
    if [[ "$NO_AOT" == true ]]; then
        BUILD_DIR="$REPO_DIR/build/linux-runtime"
    else
        BUILD_DIR="$REPO_DIR/build/linux-runtime-aot"
    fi
fi

command -v cmake   >/dev/null 2>&1 || { echo "ERROR: cmake not found" >&2; exit 1; }
command -v ninja   >/dev/null 2>&1 || { echo "ERROR: ninja not found" >&2; exit 1; }
command -v clang   >/dev/null 2>&1 || { echo "ERROR: clang not found" >&2; exit 1; }
command -v clang++ >/dev/null 2>&1 || { echo "ERROR: clang++ not found" >&2; exit 1; }
command -v python3 >/dev/null 2>&1 || { echo "ERROR: python3 not found" >&2; exit 1; }

if [[ ! -f /usr/include/vulkan/vulkan.h ]]; then
    echo "ERROR: Vulkan headers (/usr/include/vulkan/vulkan.h) not found. Install libvulkan-dev." >&2
    exit 1
fi

PPU_BOOT_DIR="$AOT_DIR/ppu-gen/boot"
SPU_AOT_DIR="$AOT_DIR/spu/aot-all"

echo "=== Sonic 4 Episode I Recompiled -- Linux Build ==="
echo "   Config:    $CONFIG"
echo "   Build dir: $BUILD_DIR"
echo "   Jobs:      $JOBS"
echo "   Native:    $NATIVE_DIR"

if [[ "$NO_AOT" == false ]]; then
    NEED_AOT_GEN=false
    if [[ "$REGEN_AOT" == true ]]; then
        NEED_AOT_GEN=true
    elif [[ ! -f "$PPU_BOOT_DIR/ppu_recomp.h" || ! -f "$SPU_AOT_DIR/spu_workloads.c" ]]; then
        NEED_AOT_GEN=true
    fi

    if [[ "$NEED_AOT_GEN" == true ]]; then
        if [[ -z "$ELF_PATH" ]]; then
            DEFAULT_PREPARED_ELF="${XDG_DATA_HOME:-$HOME/.local/share}/Sonic4Recomp/Games/NPEB00153/Prepared/self/EU_Retail.ELF"
            if [[ -z "$REGION" && -f "$DEFAULT_PREPARED_ELF" ]]; then
                ELF_PATH="$DEFAULT_PREPARED_ELF"
            else
                echo "ERROR: AOT sources not found at $PPU_BOOT_DIR and no --elf provided." >&2
                echo "       Pass --elf /path/to/EU_Retail.ELF (or --no-aot for runtime-lib smoke build)." >&2
                exit 1
            fi
        fi
        if [[ ! -f "$ELF_PATH" ]]; then
            echo "ERROR: ELF file not found: $ELF_PATH" >&2
            exit 1
        fi

        echo ""
        echo "== Step 1: Verifying EBOOT ELF SHA-256 =="
        python3 - "$ELF_PATH" "$EXPECTED_HASHES" <<'PY'
import hashlib, json, pathlib, sys
elf_path = pathlib.Path(sys.argv[1])
expected = json.loads(pathlib.Path(sys.argv[2]).read_text())["elf_sha256"].lower()
actual = hashlib.sha256(elf_path.read_bytes()).hexdigest().lower()
if actual != expected:
    raise SystemExit(f"ERROR: ELF SHA-256 mismatch: {actual} != {expected}")
print(f"   OK: the executable this build is for ({actual})")
PY

        echo ""
        echo "== Step 2: PPU AOT Lifting & Boot Slice Selection =="
        PPU_META_DIR="$AOT_DIR/ppu"
        PPU_GEN_DIR="$AOT_DIR/ppu-gen"
        mkdir -p "$PPU_META_DIR" "$PPU_GEN_DIR"
        cp -f "$ELF_PATH" "$PPU_META_DIR/input.elf"

        python3 "$PS3RECOMP_DIR/tools/ppu_loader.py" "$PPU_META_DIR/input.elf" --output "$PPU_META_DIR"
        CODE_END="$(python3 - "$PPU_META_DIR/input.elf" "$PS3RECOMP_DIR/tools" <<'PY'
import sys
sys.path.insert(0, sys.argv[2])
from elf_parser import ELFFile
elf = ELFFile(sys.argv[1])
elf.load()
end = max((s.sh_addr + s.sh_size for s in elf.section_headers if s.sh_flags & 4), default=0)
print(hex(end) if end else "")
PY
)"
        LIFTER_ARGS=(
            "$PPU_META_DIR/input.elf"
            --functions "$PPU_META_DIR/input.functions.json"
            --hle-stubs "$PPU_META_DIR/input.imports.json"
            --jobs "$JOBS"
            --single-file
            --output "$PPU_GEN_DIR"
        )
        if [[ -n "$CODE_END" ]]; then
            LIFTER_ARGS+=(--code-end "$CODE_END")
        fi
        python3 "$PS3RECOMP_DIR/tools/ppu_lifter.py" "${LIFTER_ARGS[@]}"

        if [[ -n "$REGION" ]]; then
            python3 "$REPO_DIR/tools/regions/region_sources.py" --map "$REGION_MAP" --selection "$BOOT_SELECTION" \
                --functions "$PPU_META_DIR/input.functions.json" --imports "$PPU_META_DIR/input.imports.json" \
                --out "$PPU_META_DIR/boot_selection.json"
            BOOT_SELECTION="$PPU_META_DIR/boot_selection.json"
        fi
        PYTHONPATH="$NATIVE_DIR/src" python3 - "$PPU_GEN_DIR" "$BOOT_SELECTION" "$REGION_MAP" <<'PY'
import json, sys
from ps3native.codegen import guard_sources
from ps3native.boot_subset import select_boot
guard_sources(sys.argv[1])
sel = json.load(open(sys.argv[2], encoding="utf-8"))
select_boot(sys.argv[1], sel["entry"], limit=len(sel["selected"]), seeds=sel["selected"], apply_sonic4_patches=True,
            region_map=sys.argv[3] or None)
PY

        echo ""
        echo "== Step 3: SPU AOT Lifting (all embedded SPU ELFs) =="
        mkdir -p "$SPU_AOT_DIR"
        python3 "$PS3RECOMP_DIR/tools/build_spu_workloads.py" \
            --input "$ELF_PATH" \
            --lifted "$SPU_AOT_DIR" \
            --out "$SPU_AOT_DIR/spu_workloads.c" \
            --register-fn sonic4_spu_register \
            --constructor
    fi

    echo ""
    echo "== Verifying Sonic 4 Post-Lift AOT Patches =="
    python3 "$NATIVE_DIR/src/ps3native/sonic4_aot_patches.py" --apply "$PPU_BOOT_DIR" ${REGION_MAP:+--region-map "$REGION_MAP"}
    echo "   PPU AOT: $PPU_BOOT_DIR"
    echo "   SPU AOT: $SPU_AOT_DIR"
fi

mkdir -p "$BUILD_DIR"
export CC=clang
export CXX=clang++

CMAKE_ARGS=(
    -S "$NATIVE_DIR"
    -B "$BUILD_DIR"
    -G Ninja
    -DCMAKE_BUILD_TYPE="$CONFIG"
    -DCMAKE_C_COMPILER=clang
    -DCMAKE_CXX_COMPILER=clang++
    -DPS3RECOMP_RSX_VULKAN=ON
    -DPS3RECOMP_RSX_OPENGL=ON
    -DPS3RECOMP_ATRAC_LGPL=OFF
    -DPS3RECOMP_FIBER_BACKEND=ucontext
    -DPS3RECOMP_BUILD_TESTS=OFF
    -DPS3RECOMP_VULKAN_INCLUDE_DIR=/usr/include
    -DSONIC4_REGION_MAP="$REGION_MAP"
)

if [[ "$NO_AOT" == false ]]; then
    CMAKE_ARGS+=(
        -DPS3_NATIVE_RECOMP_DIR="$PPU_BOOT_DIR"
        -DPS3_NATIVE_SPU_DIR="$SPU_AOT_DIR"
    )
else
    CMAKE_ARGS+=(
        -DPS3_NATIVE_RECOMP_DIR=""
        -DPS3_NATIVE_SPU_DIR=""
    )
fi

echo ""
echo "== Configuring CMake =="
cmake "${CMAKE_ARGS[@]}"

if [[ "$NO_AOT" == true ]]; then
    echo ""
    echo "== Building ps3recomp_runtime (--no-aot) =="
    ninja -C "$BUILD_DIR" -j "$JOBS" ps3recomp_runtime
    ls -lh "$BUILD_DIR/external/ps3recomp/libps3recomp_runtime.a"
    exit 0
fi

echo ""
echo "== Building ps3-native executable =="
ninja -C "$BUILD_DIR" -j "$JOBS" ps3-native

RUNTIME_SHA="$(sha256sum "$BUILD_DIR/ps3-native" | awk '{print $1}')"
echo ""
echo "== Runtime Build Complete =="
echo "   Binary:  $BUILD_DIR/ps3-native"
echo "   SHA-256: $RUNTIME_SHA"

if [[ "$WITH_LAUNCHER" == true ]]; then
    echo ""
    echo "== Building Rust Launcher (release) =="
    SONIC4_RUNTIME_SHA256="$RUNTIME_SHA" cargo build --manifest-path "$REPO_DIR/launcher/Cargo.toml" --release --offline
    mkdir -p "$REPO_DIR/launcher/target/release/Runtime"
    cp -f "$BUILD_DIR/ps3-native" "$REPO_DIR/launcher/target/release/Runtime/ps3-native"
    chmod +x "$REPO_DIR/launcher/target/release/Runtime/ps3-native"
    cargo build --release --offline --manifest-path "$REPO_DIR/online-client/game-bridge/Cargo.toml" --target-dir "$REPO_DIR/build/online-bridge"
    cp -f "$REPO_DIR/build/online-bridge/release/libsonic4_online.so" "$REPO_DIR/launcher/target/release/Runtime/"
    echo "   Launcher: $REPO_DIR/launcher/target/release/Sonic4RecompLauncher"
    echo "   Bundled:  $REPO_DIR/launcher/target/release/Runtime/ps3-native"
fi
