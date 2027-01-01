# Native mesh drawing

The meshes of the game go to Vulkan without RSX commands: the functions of SEGA's graphics library that used to write them no
longer do, and nothing reads them back. On by default; *Settings > Graphics > Native mesh drawing* turns it off, after a warning.

The RSX is **not** gone. 2D drawing, draws from vertex arrays, clears, render targets, copies, and synchronisation still go through it, and so does
every call this code does not take.

## How it works

1. **Hooks** (`guest_hooks.cpp`): 14 functions of the library, through the hook mechanism of `runtime/common/ultrawide`, which also moves the
   addresses for the other editions ([docs/REGIONS.md](../../../docs/REGIONS.md)).
2. **List** (`nr_list.*`, game thread): each call appends its values to a ring. The original body does not run, but what it would leave in the
   game's memory is still written. The command queue gets a marker of two words, "play the list up to here", so the order with everything that stays on the RSX
   is kept. When the queue has no room for a marker, the original function runs.
3. **Player** (`nr_play.inc`, RSX thread): at a marker, applies only the values that changed, then draws.
4. **Kept materials** (`nr_direct.inc`): the first draw of a material takes the usual way and its preparation is kept. The next ones with the same
   state go straight to the backend. Anything made or released among targets, textures and pipelines (`nr_epoch`) ends what was kept.

With OpenGL and with `PS3RECOMP_RSX_STRICT=1` only step 4 is left out.

## `SONIC4_NATIVE_DRAW`

| Value | Effect |
|---|---|
| unset, `1` | On |
| `0` | Off: the original functions run |
| `8` | Test: the originals also write, and the state made from the list alone is compared with the RSX's at every call |
| `9` | Measures: groups of 8 frames, original and native in turn (`NR_SWAP=1` starts with the other) |
| `10` | Control of `9`: both sides are the original |
| `11` | Test: native, and every Vulkan call is compared with the ones of the usual way |

`NR_DIRECT_OUT=<file>` takes the report of the tests, rewritten every 600 frames; `NR_A` and `NR_B` are the first and last frame counted.

## Nintendo Switch

Left out. That port already skips repeated commands in the same functions (`runtime/switch/skip_repeats.py`) and its patches are made for the engine
without this code, so `runtime/switch/patch_sources.py` takes it out and the option is hidden. Whether this way would be faster there was not measured.

