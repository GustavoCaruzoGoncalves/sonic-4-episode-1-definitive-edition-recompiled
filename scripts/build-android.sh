#!/usr/bin/env bash
# Build the Sonic 4 Recomp Android APK (arm64-v8a) from source on Linux.
#
# Required:
#   ANDROID_SDK or ANDROID_HOME  Android SDK with NDK 28.2.13676358
#   SDL2_SOURCE                  SDL2 2.32.8 source tree
#   GLSLANG_SOURCE               glslang source tree
#
# Optional:
#   AOT_BOOT / AOT_SPU           Existing PPU/SPU AOT directories
#   REGIONS                      Other editions to include, such as "NPUB30127 NPJB00035 NPHB00187" (docs/REGIONS.md).
#                                Their code: tools/regions/game_code.py --android --region ID --out build/android-aot-ID
#   BUILD_DIR                    Default: build/android
#   JOBS                         Default: nproc
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
ANDROID_SDK="${ANDROID_SDK:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
NDK_VERSION="${NDK_VERSION:-28.2.13676358}"
SDL2_SOURCE="${SDL2_SOURCE:-}"
GLSLANG_SOURCE="${GLSLANG_SOURCE:-}"
BUILD_DIR="${BUILD_DIR:-$REPO_DIR/build/android}"
JOBS="${JOBS:-$(nproc)}"
# Android runtime is PS3_NATIVE_STRICT and needs the Android lifter output
# (ppu_aot_frame). Linux AOT cannot be reused.
AOT_BOOT="${AOT_BOOT:-$REPO_DIR/build/android-aot/ppu-gen/boot}"
AOT_SPU="${AOT_SPU:-$REPO_DIR/build/android-aot/spu/aot}"

if [[ -z "$SDL2_SOURCE" || -z "$GLSLANG_SOURCE" ]]; then
    echo "ERROR: set SDL2_SOURCE and GLSLANG_SOURCE" >&2
    exit 1
fi

NDK="$ANDROID_SDK/ndk/$NDK_VERSION"
TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake"
NDK_BIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
if [[ ! -f "$TOOLCHAIN_FILE" ]]; then
    echo "ERROR: NDK $NDK_VERSION not found in $ANDROID_SDK" >&2
    exit 1
fi
if [[ ! -d "$AOT_BOOT" || ! -d "$AOT_SPU" ]]; then
    echo "ERROR: AOT directories missing: $AOT_BOOT / $AOT_SPU" >&2
    exit 1
fi

mkdir -p "$BUILD_DIR"
TOOLCHAIN="$BUILD_DIR/android-arm64.toolchain.cmake"
cat > "$TOOLCHAIN" <<EOF
set(CMAKE_SYSTEM_NAME Android)
set(CMAKE_SYSTEM_VERSION 28)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_ANDROID_ARCH_ABI arm64-v8a)
set(CMAKE_ANDROID_NDK "$NDK")
set(ANDROID_ABI arm64-v8a)
set(ANDROID_PLATFORM android-28)
set(ANDROID_STL c++_static)
include("$TOOLCHAIN_FILE")
EOF

COMMON=(
    -G Ninja
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN"
    -DCMAKE_BUILD_TYPE=Release
)

SDL2_INSTALL="$BUILD_DIR/sdl2-install"
if [[ ! -f "$SDL2_INSTALL/lib/cmake/SDL2/SDL2Config.cmake" ]] || grep -q 'G:/' "$SDL2_INSTALL/lib/cmake/SDL2/SDL2Config.cmake" 2>/dev/null \
    || grep -q 'libGLES' "$SDL2_INSTALL/lib/libSDL2.so" 2>/dev/null; then
    cmake -S "$SDL2_SOURCE" -B "$BUILD_DIR/sdl2" "${COMMON[@]}" \
        -DCMAKE_INSTALL_PREFIX="$SDL2_INSTALL" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF \
        -DSDL_OPENGLES=OFF
    cmake --build "$BUILD_DIR/sdl2" --target install --parallel "$JOBS"
fi

GLSLANG_INSTALL="$BUILD_DIR/glslang-install"
if [[ ! -d "$GLSLANG_INSTALL/lib/cmake/glslang" ]]; then
    cmake -S "$GLSLANG_SOURCE" -B "$BUILD_DIR/glslang" "${COMMON[@]}" \
        -DCMAKE_INSTALL_PREFIX="$GLSLANG_INSTALL" -DENABLE_OPT=OFF -DENABLE_GLSLANG_BINARIES=OFF \
        -DGLSLANG_TESTS=OFF -DBUILD_EXTERNAL=OFF -DENABLE_GLSLANG_JS=OFF -DENABLE_PCH=OFF -DGLSLANG_ENABLE_INSTALL=ON
    cmake --build "$BUILD_DIR/glslang" --target install --parallel "$JOBS"
fi

MAIN_BUILD="$BUILD_DIR/native"
native() { # <build folder> <boot> <spu> [option...]
cmake -S "$REPO_DIR/runtime/android/ps3-native" -B "$1" "${COMMON[@]}" \
    -DPS3RECOMP_FIBER_BACKEND=aarch64 -DPS3RECOMP_RSX_VULKAN=ON -DPS3RECOMP_BUILD_TESTS=OFF \
    -DPS3RECOMP_ATRAC_LGPL=OFF \
    -DPS3RECOMP_VULKAN_INCLUDE_DIR="$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/include" \
    -DSDL2_DIR="$SDL2_INSTALL/lib/cmake/SDL2" \
    -Dglslang_DIR="$GLSLANG_INSTALL/lib/cmake/glslang" \
    -DPS3_NATIVE_RECOMP_DIR="$2" -DPS3_NATIVE_SPU_DIR="$3" "${@:4}"
cmake --build "$1" --target ps3-native-module --parallel "$JOBS"
}
native "$MAIN_BUILD" "$AOT_BOOT" "$AOT_SPU"
for id in ${REGIONS:-}; do
    code="$REPO_DIR/build/android-aot-$id"
    native "$BUILD_DIR/native-$id" "$code/boot" "$code/spu/aot" -DSONIC4_REGION_MAP="$REPO_DIR/runtime/regions/$id.json"
done

export CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER="$NDK_BIN/aarch64-linux-android29-clang"
# ring/cc look for aarch64-linux-android-clang. NDK 28 only ships API-level wrappers.
export CC_aarch64_linux_android="$NDK_BIN/aarch64-linux-android29-clang"
export AR_aarch64_linux_android="$NDK_BIN/llvm-ar"
# The launcher: the same Rust crate as Windows and Linux, as a NativeActivity library.
(
    cd "$REPO_DIR/android/launcher"
    cargo build --release --locked --jobs "$JOBS"
)
LAUNCHER_SO="$REPO_DIR/android/launcher/target/aarch64-linux-android/release/libsonic4launcher.so"

JNI="$BUILD_DIR/jniLibs/arm64-v8a"
mkdir -p "$JNI"
"$NDK_BIN/llvm-strip" --strip-debug -o "$JNI/libmain.so" "$MAIN_BUILD/libmain.so"
rm -f "$JNI"/libmain_*.so
for id in ${REGIONS:-}; do "$NDK_BIN/llvm-strip" --strip-debug -o "$JNI/libmain_$id.so" "$BUILD_DIR/native-$id/libmain.so"; done
"$NDK_BIN/llvm-strip" --strip-unneeded -o "$JNI/libSDL2.so" "$SDL2_INSTALL/lib/libSDL2.so"
rm -f "$JNI/libsonic4prep.so" # shipped up to 0.9.0-beta.2
"$NDK_BIN/llvm-strip" --strip-unneeded -o "$JNI/libsonic4launcher.so" "$LAUNCHER_SO"
python3 "$REPO_DIR/scripts/neutral_paths.py" "$JNI"/*.so

# Vulkan is the only graphics API of this app.
for so in "$JNI"/*.so; do
    if "$NDK_BIN/llvm-readelf" -d "$so" | grep -E 'libGLES|libEGL'; then
        echo "ERROR: $so links OpenGL ES" >&2
        exit 1
    fi
done

printf 'sdk.dir=%s\n' "$ANDROID_SDK" > "$REPO_DIR/android/local.properties"
(
    cd "$REPO_DIR/android"
    bash ./gradlew --no-daemon -q assembleRelease "-Psonic4.jniLibs=$BUILD_DIR/jniLibs"
)

VERSION="$(sed -n 's/.*versionName "\([^"]*\)".*/\1/p' "$REPO_DIR/android/app/build.gradle" | head -1)"
APK_DIR="$REPO_DIR/android/app/build/outputs/apk/release"
DIST="$REPO_DIR/build/dist"
mkdir -p "$DIST"
if [[ -f "$APK_DIR/app-release.apk" ]]; then
    OUT="$DIST/Sonic4-Recompiled-Android-ARM64-v${VERSION}.apk"
    cp -f "$APK_DIR/app-release.apk" "$OUT"
else
    OUT="$DIST/Sonic4-Recompiled-Android-ARM64-v${VERSION}-unsigned.apk"
    cp -f "$APK_DIR/app-release-unsigned.apk" "$OUT"
    echo "WARNING: APK is unsigned (SONIC4_KEYSTORE not set)" >&2
fi
echo "== APK: $OUT"
sha256sum "$OUT"
