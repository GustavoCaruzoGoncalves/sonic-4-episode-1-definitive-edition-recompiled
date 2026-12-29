#!/usr/bin/env bash
# The touch controls on the PC: the checks, and pictures of the options in every language.
#   tests/run.sh [OUT]        fonts: fc-match's answer for each script
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; out="${1:-$(mktemp -d)}"; res="$here/../../../../android/app/src/main/res"
cc -g -Wall -Wextra -fsanitize=address,undefined -I"$here/.." "$here/test_touch.c" "$here/../nx_touch.c" -lm -lpthread -o "$out/test"; "$out/test"
python3 "$here/../make_atlas.py" "$res/raw" "$out/atlas.bin"; python3 "$here/../make_strings.py" "$res" "$out/nx_touch_strings.h"
# The PC's FreeType; without its headers, those of the Switch portlib with the PC's library.
if pkg-config --exists freetype2; then ftc="$(pkg-config --cflags freetype2)" ftl="$(pkg-config --libs freetype2)"
else ftc="-I${DEVKITPRO:-$here/../../../../build/switch/devkitpro}/portlibs/switch/include/freetype2" ftl="-l:libfreetype.so.6"; fi
cc -g -O1 -Wall -Wextra -fsanitize=address,undefined -I"$here/.." -I"$out" $ftc -I"$here/../../controls" -I"$here/../../../common/controls" "$here/preview.c" "$here/../nx_touch.c" "$here/../nx_touch_text.c" "$here/../../controls/nx_draw.c" "$here/../../../common/controls/pad_text.c" $ftl -lm -lpthread -o "$out/preview"
ASAN_OPTIONS=detect_leaks=0 "$out/preview" "$out" "$(fc-match -f '%{file}' sans)" "$(fc-match -f '%{file}' 'sans:lang=ja')" "$(fc-match -f '%{file}' 'sans:lang=zh-cn')" "$(fc-match -f '%{file}' 'sans:lang=ko')"
