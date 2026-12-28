#!/usr/bin/env bash
# The controller icons on the PC: runtime/common/glyphs/tests/run.sh [OUT]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; out="${1:-$(mktemp -d)}"; mkdir -p "$out"
cc -g -O2 -std=gnu11 -Wall -Wextra -fsanitize=address,undefined -I"$here/.." -I"$here/../../controls" \
    "$here/test_glyphs.c" "$here"/../*.c "$here/../../controls/pad_map.c" -lm -o "$out/glyphs"
cd "$out" && ./glyphs
