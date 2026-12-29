#!/usr/bin/env bash
# The mapping and the options screen on the PC, with pictures: tests/run.sh [OUT]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; out="${1:-$(mktemp -d)}"; sw="$here/../.."; common="$sw/../common/controls"; glyphs="$sw/../common/glyphs"; mkdir -p "$out"
san="-g -O1 -std=gnu11 -Wall -Wextra -fsanitize=address,undefined"
cc $san -DPAD_USUAL_DEAD_ZONE=12 "$common/pad_map.c" "$common/test_pad_map.c" -o "$out/map"; (cd "$out" && ./map)
cc $san "$common/test_press_latch.c" -lpthread -o "$out/latch"; "$out/latch"
python3 "$sw/touch/make_strings.py" "$sw/../../android/app/src/main/res" "$out/nx_touch_strings.h"
if pkg-config --exists freetype2; then ftc="$(pkg-config --cflags freetype2)" ftl="$(pkg-config --libs freetype2)"
else ftc="-I${DEVKITPRO:-$sw/../../build/switch/devkitpro}/portlibs/switch/include/freetype2" ftl="-l:libfreetype.so.6"; fi
cc $san -DLIST_Y_TEST=170 -I"$out" -I"$here/.." -I"$sw/touch" -I"$common" -I"$glyphs" $ftc "$here/test_menu.c" "$here/../pad_menu.c" "$here/../nx_draw.c" "$common/pad_text.c" "$common/pad_map.c" "$glyphs/glyphs.c" "$sw/touch/nx_touch_text.c" $ftl -lm -lpthread -o "$out/menu"
ASAN_OPTIONS=detect_leaks=0 "$out/menu" "$out" "$(fc-match -f '%{file}' sans)" "$(fc-match -f '%{file}' 'sans:lang=ja')" "$(fc-match -f '%{file}' 'sans:lang=zh-cn')" "$(fc-match -f '%{file}' 'sans:lang=ko')"
