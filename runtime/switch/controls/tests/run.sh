#!/usr/bin/env bash
# The mapping and the options screen on the PC, with pictures: tests/run.sh [OUT]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; out="${1:-$(mktemp -d)}"; sw="$here/../.."; common="$sw/../common/controls"; glyphs="$sw/../common/glyphs"; mkdir -p "$out"
san="-g -O1 -std=gnu11 -Wall -Wextra -fsanitize=address,undefined"
cc $san -DPAD_USUAL_DEAD_ZONE=12 "$common/pad_map.c" "$common/test_pad_map.c" -o "$out/map"; (cd "$out" && ./map)
cc $san "$common/test_press_latch.c" -lpthread -o "$out/latch"; "$out/latch"
mkdir -p "$out/hid"       # a few types of libnx are all that nx_motion.c needs
cat > "$out/hid/switch.h" <<'H'
#pragma once
#include <stdint.h>
#include <stdlib.h>
typedef uint32_t u32; typedef uint64_t u64; typedef int32_t s32; typedef u32 Result;
#define R_SUCCEEDED(r) ((r) == 0)
#define R_FAILED(r) ((r) != 0)
typedef enum { HidNpadIdType_No1 = 0, HidNpadIdType_Handheld = 0x20 } HidNpadIdType;
typedef enum { HidNpadStyleTag_NpadFullKey = 1, HidNpadStyleTag_NpadHandheld = 2, HidNpadStyleTag_NpadJoyDual = 4, HidNpadStyleTag_NpadJoyLeft = 8,
               HidNpadStyleTag_NpadJoyRight = 16, HidNpadStyleTag_NpadHandheldLark = 256, HidNpadStyleSet_NpadStandard = 31 } HidNpadStyleTag;
enum { HidSixAxisSensorAttribute_IsConnected = 1 };
typedef struct { u32 type_value; } HidSixAxisSensorHandle;
typedef struct { float x, y, z; } HidVector;
typedef struct { u64 delta_time, sampling_number; HidVector acceleration, angular_velocity, angle; u32 attributes, reserved; } HidSixAxisSensorState;
u32 hidGetNpadStyleSet(HidNpadIdType); Result hidGetSixAxisSensorHandles(HidSixAxisSensorHandle*, s32, HidNpadIdType, HidNpadStyleTag);
Result hidStartSixAxisSensor(HidSixAxisSensorHandle); Result hidStopSixAxisSensor(HidSixAxisSensorHandle);
size_t hidGetSixAxisSensorStates(HidSixAxisSensorHandle, HidSixAxisSensorState*, size_t);
H
cc $san -I"$out/hid" -I"$here/.." -I"$sw/touch" -I"$glyphs" -I"$common" -I"$sw/../common/motion" "$here/test_motion.c" "$here/../nx_motion.c" "$sw/../common/motion/motion.c" -lm -o "$out/motion"; "$out/motion" 2>/dev/null
python3 "$sw/touch/make_strings.py" "$sw/../../android/app/src/main/res" "$out/nx_touch_strings.h"
if pkg-config --exists freetype2; then ftc="$(pkg-config --cflags freetype2)" ftl="$(pkg-config --libs freetype2)"
else ftc="-I${DEVKITPRO:-$sw/../../build/switch/devkitpro}/portlibs/switch/include/freetype2" ftl="-l:libfreetype.so.6"; fi
cc $san -DLIST_Y_TEST=170 -I"$out" -I"$here/.." -I"$sw/touch" -I"$common" -I"$glyphs" -I"$sw/../common/quick_menu" $ftc "$here/test_menu.c" "$here/../pad_menu.c" "$here/../nx_quick_menu.c" "$sw/../common/quick_menu/quick_menu.c" "$here/../nx_draw.c" "$common/pad_text.c" "$common/pad_map.c" "$glyphs/glyphs.c" "$sw/touch/nx_touch_text.c" $ftl -lm -lpthread -o "$out/menu"
ASAN_OPTIONS=detect_leaks=0 "$out/menu" "$out" "$(fc-match -f '%{file}' sans)" "$(fc-match -f '%{file}' 'sans:lang=ja')" "$(fc-match -f '%{file}' 'sans:lang=zh-cn')" "$(fc-match -f '%{file}' 'sans:lang=ko')"
