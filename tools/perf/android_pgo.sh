#!/usr/bin/env bash
# Record the profile the Android build is optimized with (cmake/android_pgo.profdata).
#   tools/perf/android_pgo.sh REC LAST_FLIP SERIAL[:HEIGHT]...
# Builds an instrumented library in build/android/native-pgo, replays REC (see
# android_bench.py) with it on each device and merges the counters. It leaves the
# instrumented APK on the devices: install a normal build afterwards. Needs a
# finished scripts/build-android.sh.
set -euo pipefail
R="$(cd "$(dirname "$0")/../.." && pwd)"; B="$R/build/android"; W="$B/native-pgo"
REC="$1"; STOP="$2"; shift 2
LLVM="$(dirname "$(sed -n 's/^CMAKE_AR:[A-Z]*=//p' "$B/native/CMakeCache.txt")")"
FILES=/data/user/0/com.sonic4recomp/files
# The settings of the normal build, instrumented.
mapfile -t ARGS < <(grep -E '^(CMAKE_TOOLCHAIN_FILE|CMAKE_BUILD_TYPE|PS3RECOMP_[A-Z_]+|SDL2_DIR|glslang_DIR|PS3_NATIVE_(RECOMP|SPU)_DIR):' "$B/native/CMakeCache.txt" | sed 's/^/-D/')
cmake -S "$R/runtime/android/ps3-native" -B "$W" -G Ninja "${ARGS[@]}" -DPS3_NATIVE_PGO=generate >/dev/null
cmake --build "$W" --target ps3-native-module --parallel "$(nproc)"
JNI="$W/jniLibs"; mkdir -p "$JNI/arm64-v8a" "$W/raw"
cp "$B"/jniLibs/arm64-v8a/*.so "$JNI/arm64-v8a/"
"$LLVM/llvm-strip" --strip-debug -o "$JNI/arm64-v8a/libmain.so" "$W/libmain.so"
(cd "$R/android" && bash ./gradlew -q assembleDebug "-Psonic4.jniLibs=$JNI")
rm -f "$W"/raw/*.profraw
for device in "$@"; do (
    serial="${device%%:*}"; height="${device#*:}"; [[ "$height" == "$device" ]] && height=720
    adb -s "$serial" install -r --no-streaming "$R/android/app/build/outputs/apk/debug/app-debug.apk" </dev/null
    python3 "$R/tools/perf/android_bench.py" --serial "$serial" --rec "$REC" --stop "$STOP" --out "$W/raw" \
        --label pgo --limit 900 --env PS3RECOMP_PGO_FILE="$FILES/pgo.profraw" \
        --env RSX_VK_TARGET_RES="$height" --env RSX_VK_OFFSCREEN_RES="$height" </dev/null
    adb -s "$serial" exec-out run-as com.sonic4recomp cat files/pgo.profraw </dev/null > "$W/raw/$serial.profraw"
    adb -s "$serial" shell run-as com.sonic4recomp rm -f files/pgo.profraw </dev/null
) & done; wait
"$LLVM/llvm-profdata" merge -sparse -o "$R/runtime/android/ps3-native/cmake/android_pgo.profdata" "$W"/raw/*.profraw
"$LLVM/llvm-profdata" show "$R/runtime/android/ps3-native/cmake/android_pgo.profdata" | tail -8
