#!/bin/bash
# spu_lanes.sh <dir with spu_recomp.c from android_aot_spu.py> <image.elf> <recorded states> [work dir]
set -e
here=$(cd "$(dirname "$0")/.." && pwd); root=$here/../..; w=${4:-$(mktemp -d)}; mkdir -p "$w"
[ "$1/spu_recomp.c" -ef "$w/spu_recomp.c" ] || cp "$1/spu_recomp.c" "$w/spu_recomp.c"
python3 - "$here" "$w" "$2" <<'P'
import re, sys
sys.path.insert(0, sys.argv[1])
import spu_lanes
from pathlib import Path
c = Path(sys.argv[2], "spu_recomp.c"); text = c.read_text()
named = spu_lanes.allowed(text, sys.argv[3])
Path(sys.argv[2], "named.h").write_text("static const uint32_t named_list[] = {" + ",".join(map(str, sorted(named))) + "};\n")
import os
if not os.environ.get("AS_TRANSLATED"): print(spu_lanes.optimize(c, sys.argv[3]))     # AS_TRANSLATED=1 checks the test itself
P
cp "$here/include/nx_spu_lanes.h" "$w/"   # not the whole folder: it stands in for system headers
spu=$root/runtime/android/ps3-native/external/ps3recomp/runtime/spu
reg=$(grep -oE "\w+_spu_recomp_register" "$w/spu_recomp.c" | head -1)
f="-O0 -w -DPS3_NATIVE_STRICT -DSPU_REGISTER=$reg -DNAMED=\"named.h\" -I$spu -I$(dirname "$2") -I$w"
clang $f -include nx_spu_lanes.h -c "$w/spu_recomp.c" -o "$w/code.o" & clang $f -c "$here/tests/spu_lanes_diff.c" -o "$w/diff.o"; wait
clang "$w/code.o" "$w/diff.o" -lm -o "$w/diff"
n=$(nproc); bad=0
for ((i = 0; i < n; i++)); do "$w/diff" "$3" $i $n > "$w/out.$i" & p[i]=$!; done
for ((i = 0; i < n; i++)); do wait ${p[i]} || bad=1; done
cat "$w"/out.*; exit $bad
