# Windows / Linux parity — Sonic 4 Episode I

Updated 2026-12-18. AOT was not regenerated.

## AutoLoad2

Windows and Android return the `savedata_execute` result from `cellSaveDataAutoLoad2`. Linux converted `CELL_SAVEDATA_ERROR_NODATA` into `CELL_OK`. The Sonic caller treats zero differently from any other code, so that swap reported a load that never read a file. Linux now returns the original code, like the other two platforms. `cellSaveDataAutoLoad` (the older variant used by flOw) still uses the compatibility return.

The binary that already showed the title is preserved as `ps3-native.pre-autoload2-2340ce73` (SHA-256 `2340ce7384ea9bb974920ac50ddd627afec1f0afcaeac79359f1c53197b162a2`) and in the launcher copy. The current binary, which also has the `sink_end` counters and the `func_000B0038` log, is `e0d78ac7edd65ebf45e602611934dd1931e9ea8643d246545804652309501cb5`.

## New Game, measured on the framebuffer

`PS3RECOMP_VK_DUMP` reads the target, not the window. With the menu open (New Game highlighted, `/tmp/sonic4-ng3/menu.png`) CROSS leaves the target black (`/tmp/sonic4-ng3/after2.png`) and `draws` stays at 2. The only new reads after that CROSS are `D_CMN_WIN.AMB` and `D_CMN_MSG_US.AMB`, both CRILAYLA. Stage geometry is not requested. The total of 21,657,300 bytes was the 50-line log cap, not the end of `data.cpk`.

The title graphics path is the draw engine, enabled by `PS3RECOMP_VK_GUEST_PROGRAMS=1`. Without that variable the same binary starts on the vtable path.

The engine does not drop the frame. On the black screen, `sink_end` is called 240 times every 120 frames and all 240 run. The pass is an untextured blended draw to target `0x02A50000`, then a blit of that surface to the display. The two CRILAYLA files are the common window frame and the OK/YES/NO text, read by the CriFs worker (`func_0020FAB8`). The function that would enumerate `ZONE11_MAP.AMB` (`func_00052640`, called only by `func_000AF1BC`) is not entered. `func_000B0038` and `func_000C5CE0`, which arm that OPD, are also not entered. A new profile and a profile with a save stay on the same black screen.

## Audio

Unchanged: the port reaches `cellAudio` with big-endian floats of magnitude ~1e-9. Windows reads the same format. Peak 0 is born before the mixer.

---

Updated 2026-12-18. The previous-session binary is `build/linux-runtime-aot/ps3-native.pre-autoload2-2340ce73`, SHA-256 `2340ce7384ea9bb974920ac50ddd627afec1f0afcaeac79359f1c53197b162a2`.

## New Game and audio, measured again

The 1920×1080 title screen is still drawn (`/tmp/sonic4-play/t14.png`). After CROSS the window goes black (`t30.png`, one colour), draws drop to 2 and `data.cpk` stops at 21,657,300 bytes. Present continues.

The `cellAudio` ring contains big-endian floats of magnitude ~1e-9 (1024 of 2048 words with a plausible exponent). Windows also interprets the port as big-endian float. Peak 0 is born before the mixer. `ppu_memset_coherent` on the ring clear does not produce an audible sample.

Two HLE calls that Windows already had, and that Linux answered with an empty `CELL_OK`, are now implemented: `cellRescVideoOutResolutionId2RescBufferMode` (`0xD1CA0503`, mode 8 for 1080p) and `cellRescSetWaitFlip` (`0x0D3C22CE`). The RESC source is registered as a display buffer. That restored presentation; it did not unlock the stage or the audio.

## Game clock

The Windows build, with `PS3_NATIVE_STRICT`, does not publish the next fence when the game spins reading the reference register. It only wakes the video thread. FIFO drain and flip happen on the 60000/1001 Hz edge.

Linux did both things the Windows comment describes as the cause of a sped-up game:

- `cellGcm_ref_on_poll` published a fence every 200 µs.
- `launcher.cpp` drained the FIFO on every 4 ms poll and still presented a frame when there was no flip.

Linux now follows the strict poll rule and waits for the 16.683 ms edge. A kick between edges drains the FIFO only if no flip is pending.

Measurement in `/tmp/sonic4-pace2/stderr.log` and `/tmp/sonic4-1080/stderr.log`: `[video] edges=` lines rise by 60, and process wall time tracks `edges/59.94`. The audio mixer delivers 375 blocks every 2 s, which is the PS3 rate (187.5 blocks/s).

## Screen after the logo

In a 1280×720 window the Vulkan target is born 1280×720. The Sonic Team logo appears. The next scene creates a 1920×1080 surface and the window goes black.

In a 1920×1080 window the target is born 1920×1080. The logo passes and the game draws the real autosave notice: “This game supports autosave…”. Capture: `docs/evidence/vulkan-autosave-dialog.png`.

After Enter/Z on that window, presentation continues at 60 Hz and the image stays black. There was no error opening `data.cpk`. `cellSaveData` AutoLoad2 still receives `funcStat` `-4` on an install with no save and returns `CELL_OK`, the same shortcut Windows uses for first boot. That return does not prevent the autosave notice.

## Audio

The SDL device opens on PulseAudio, 48000 Hz, stereo, 256 samples. The mixer clock is correct. The mixed peak stays at 0. The first “non-zero” ring block was:

`raw=99E763AF D7DA062F` → big-endian floats ≈ 0.

That is not game PCM. CRI/SPU is not delivering float samples on the `cellAudio` port. Opening the device is not audible audio.

## Controllers

The SDL runtime opened `Zikway HID gamepad` on port 0 (`/dev/input/js0` and `event22` are readable by this user). The launcher no longer depends only on XInput: on Linux it reads `/dev/input/js*` with the kernel gamepad layout. The audio and controls page shows the name read from `/sys/class/input/jsN/device/name`. Buttons were not tested inside a stage.

## Settings and MangoHud

`PS3RECOMP_VK_FPS` now follows the FPS-log option instead of staying fixed at 0. `RSX_VK_PRESENT_MODE` (fifo, mailbox, immediate) is read by the Vulkan swapchain, with FIFO if the requested mode does not exist. This session logged `present mode fifo`.

On Linux, the graphics page has **Show MangoHud**. When enabled, the game process receives `MANGOHUD=1` and `LD_PRELOAD=/usr/$LIB/mangohud/libMangoHud.so`, so the PID the launcher tracks remains the game. When disabled, `MANGOHUD` is removed from that process environment. The overlay itself has not been photographed yet.

## OpenGL

The RSX OpenGL backend in this pin is the Windows file with WGL. The Linux binary rejects `PS3RECOMP_GRAPHICS_BACKEND=opengl` and does not open Vulkan instead. There is no OpenGL rendering of the game.

## What Windows has that this Linux pin still does not reproduce

- `cellGcmVideoNext` / `cellGcmVideoTick` clock tied to the PPU timebase. The launcher uses the same period, but the function is still missing from this `cellGcmSys.c`.
- WASAPI audio backend. Linux mixes through SDL/Pulse. The rate is correct; the game samples do not arrive.
- `rsx_opengl_backend.c`.

## New Game and the BGM voice

Measured on Linux on 2026-12-18. Windows was not run in this session, so there is no new peak number to compare.

New Game stays black because the `DM_SND_BGM_PLAYER_MAIN` task does not finish. Voice 1 stays at `0x80000001`: bit 31 is written by `func_00107D60` and bit 1, which `func_001081D0` requires, is not written. The functions that would write that bit are not entered. While the task lives, `func_001195B4` does not arm the stage and `ZONE11_MAP.AMB` is not read. Audio on the port stays at peak 0. Details are in `docs/SONIC4_BGM_INITIALIZATION_FIX.md`.
