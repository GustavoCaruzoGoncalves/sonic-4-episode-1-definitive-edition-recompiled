#!/usr/bin/env python3
"""Make runtime/common/glyphs/glyph_devices.inc from SDL's list of controllers.

    python3 scripts/gen_controller_devices.py PATH/TO/SDL2/src/joystick/controller_list.h

The list is Valve's (zlib licence, kept in licenses/). What it does not tell apart, this does:
Xbox Series from Xbox One, by the ids of SDL's usb_ids.h and the names the list gives.
"""
import pathlib
import re
import sys

SETS = {"PS3Controller": "PS3", "PS4Controller": "PS4", "XInputPS4Controller": "PS4", "PS5Controller": "PS5",
        "XBox360Controller": "XBOX360", "XBoxOneController": "XBOXONE", "SwitchProController": "SWITCH",
        "SwitchInputOnlyController": "SWITCH", "XInputSwitchController": "SWITCH", "SwitchJoyConLeft": "JOYCON",
        "SwitchJoyConRight": "JOYCON", "SwitchJoyConPair": "JOYCON", "SteamController": "LETTERS",
        "SteamControllerV2": "LETTERS", "SteamDeck": "LETTERS"}
SERIES = {(0x045E, 0x0B12), (0x045E, 0x0B13), (0x0E6F, 0x02D6), (0x0E6F, 0x02D9), (0x0E6F, 0x02DA), (0x20D6, 0x4001), (0x20D6, 0x4002)}
# Not in the list: Nintendo's own ids in usb_ids.h.
MORE = {(0x057E, 0x2008): "JOYCON", (0x057E, 0x200E): "JOYCON", (0x057E, 0x2017): "SWITCH", (0x057E, 0x2019): "SWITCH", (0x057E, 0x201E): "SWITCH"}

# Ids every game controller of some kind answers with; what is behind them is not known.
VAGUE = {(0x0000, 0x0000), (0x0001, 0x0001), (0x045E, 0x02FF)}
out = dict(MORE)
for line in pathlib.Path(sys.argv[1]).read_text().splitlines():
    m = re.match(r"\s*\{ MAKE_CONTROLLER_ID\( (0x\w+), (0x\w+) \), k_eControllerType_(\w+), (.*?) \},(.*)", line)
    if not m or m[3] not in SETS:
        continue
    key = int(m[1], 16), int(m[2], 16)
    kind = SETS[m[3]]
    if kind == "XBOXONE" and (key in SERIES or "Series X" in m[4] + m[5]):
        kind = "XBOXSERIES"
    if key not in VAGUE:
        out[key] = kind
path = pathlib.Path(__file__).resolve().parent.parent / "runtime/common/glyphs/glyph_devices.inc"
path.write_text("/* Made by scripts/gen_controller_devices.py from SDL's controller_list.h,\n * Copyright (C) Valve Corporation, zlib licence (altered: reduced to the icon set). */\n"
                + "".join(f"{{0x{v:04X}, 0x{p:04X}, GSET_{k}}},\n" for (v, p), k in sorted(out.items())))
print(len(out), "devices")
