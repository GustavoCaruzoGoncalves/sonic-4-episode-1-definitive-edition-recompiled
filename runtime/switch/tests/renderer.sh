#!/bin/bash
# The renderer's shortcuts (shader memo, change detection, command runs) against the originals, on the PC.
set -e
here=$(cd "$(dirname "$0")/.." && pwd); rt=$here/../android/ps3-native/external/ps3recomp; w=$(mktemp -d)
cp "$here/include/nx_hash.h" "$here/include/nx_program_memo.h" "$w/"
clang -O2 -w -msse4.1 -maes -I"$here/tests/neon" -I"$w" -I"$rt/libs/video" -I"$rt/include" "$here/tests/program_memo.c" \
    "$rt/libs/video/rsx_fp_decompiler.c" "$rt/libs/video/rsx_vp_decompiler.c" -lm -o "$w/t"
cp "$here/include/nx_dispatch_run.h" "$w/"
clang -O2 -w -msse4.1 -maes -I"$here/tests/neon" -I"$w" -I"$rt/libs/video" -I"$rt/include" "$here/tests/dispatch_run.c" "$rt/libs/video/rsx_dispatch.c" -lm -o "$w/r"
"$w/r"
"$w/t"
cp "$here/include/nx_dispatch_run.h" "$w/"
clang -O2 -w -msse4.1 -maes -I"$here/tests/neon" -I"$w" -I"$rt/libs/video" -I"$rt/include" "$here/tests/dispatch_run.c" "$rt/libs/video/rsx_dispatch.c" -lm -o "$w/r"
"$w/r"
