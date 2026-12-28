#!/bin/bash
# The leaner scheduler bookkeeping (patch_sources.SCHEDULER) against the original, on the PC.
set -e
here=$(cd "$(dirname "$0")/.." && pwd); src=$here/../android/ps3-native/src; w=$(mktemp -d)
python3 -c "import sys; sys.path.insert(0,'$here'); import patch_sources as p; from pathlib import Path; p.patched('$src/native_scheduler.cpp', p.SCHEDULER, Path('$w'))"
for v in "$src" "$w"; do
    g++ -std=c++20 -O2 -w -D__ANDROID__ -I"$src" -DSOURCE="\"$v/native_scheduler.cpp\"" "$here/tests/scheduler.cpp" -o "$w/t" -lpthread
    "$w/t" > "$w/$(basename "$v").txt"
done
cmp "$w/src.txt" "$w/$(basename "$w").txt" && { tail -1 "$w/src.txt"; echo "same decisions"; }
