# Windows / Android / Linux investigation — Sonic 4 Episode I Recompiled

Updated 2026-12-18. Investigation in progress. AOT **not** regenerated.

## Executive summary

The Linux menu at 1920×1080 with `PS3RECOMP_VK_GUEST_PROGRAMS=1` works. After New Game the framebuffer goes black and `ZONE11_MAP.AMB` is **not** requested.

**Root cause of the trial diversion (proven):** the title `key.edat` (NPD license-type **2**, content `EP0177-NPEB00153_00-SONICDL000000000`) needs the RIF key derived from the retail `.RAP`. Without `key.edat.rifkey` (or `PS3_RIF_KEY`), the FS returns ciphertext; `gsTrial` stays in DEMO and New Game loads `BUY_SCREEN` instead of `ZONE11`. The full game is in the user's own PKG + RAP. It is not a trial.

The launcher already documents the correlation: `AUDIO_KEY=FAIL` means no sound / black stages. First-screen audio and a black New Game are the **same** symptom of an invalid retail session until proven otherwise.

### AOT lock on New Game (path analysis)

In an instrumented run (`/tmp/sonic4-arm/stderr.log`, **without** `[edat] decrypted` for `key.edat`):

1. CROSS → `func_00119C5C` / `+0x228` chain to `func_00116B30` (loads/releases `D_CMN_*` — frame only, **does not** hold the screen).
2. Creates the `DM_SND_BGM_PLAYER_MAIN` task; the slot stays `busy=0x11069908`.
3. The loop stops in `func_001195B4`: it arms bit 0 of `+0x248` only when that task clears; with `busy≠0` it never exits.
4. Without that bit there is no `[menu] mode START` / `func_000B0038` / mode-15 dispatch → `func_000C5CE0` → `ZONE11_MAP`.

The black screen is therefore a **wait for the BGM player**, not for the CRILAYLA dialog. That matches the audio↔stage hypothesis and the licence/`key.edat` upstream.

CPK evidence after CROSS (test tree **without** rifkey):

1. `DEMO/CMN/D_CMN_WIN.AMB` + `DEMO/CMN/D_CMN_MSG_US.AMB`
2. `DEMO/BUY_SCREEN/D_BUY_SCREEN_US.AMB`
3. `G_ZONE1/MAPFAR/ZONE1_MAPFAR.AMB` + `DEMO/TITLE/D_TITLEOP.AMB`
4. streaming of `SOUND/SONICDL_SNG01.CPK` (peak=0)

Android (Splash Hill photo) and the RecompLauncher Prepared tree (with `.rifkey`+`.dec`) are the retail reference.

## Environment

| Item | Value |
|---|---|
| Host | Linux Mint 22.3, kernel 7.0.0-44, RTX 5060, driver 620.73.04, Plasma X11 |
| Project | `/home/gustavo/Documents/PS3RecompCodex/sonic4-integrated` |
| Linux runtime | `build/linux-runtime-aot/ps3-native` |
| Test data | `/tmp/s4/p/` (`EU_Retail.ELF` + `runtime_disc_root`) |
| Required graphics flag | `PS3RECOMP_VK_GUEST_PROGRAMS=1` |

## Step A — Recovered references

### GitHub

- `GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled`: branch `main`, last remote push 2026-12-05 (OpenGL shader / spirv-cross). Current Linux work is local.
- `gustavomorinaga/project-vekta`: several Windows diagnostic branches (`diag/fifo-fix`, `exp/windows-frame-nap`, etc.); useful as a pacing reference, not as a Sonic 4 tree.

### Mounted Windows disks

| Path | Relevant content |
|---|---|
| `/mnt/HD-2TB/PS3RecompCodex/sonic4/` | Full Windows tree, `trueancestor_game_tests_20261201` builds, launcher dist, diagnostics |
| `/mnt/HD-2TB/PS3RecompCodex/sonic4-recomp/build/dist/` | Android APKs and Windows alpha launchers |
| `/home/gustavo/Games/Recomp Library/sonic-4-episode-1-definitive-edition-recompiled/` | Windows alpha.5 package |
| `/mnt/Windows/S4EP1PS3Recomp/` | EU game ZIP |
| Proton prefix | Prepared tree with ELF + `data.cpk` + `ps3-native-module.exe` |

The `newgame_stage_20261202` experiment on the HD produced nearly black BMP frames; the log shows a failure opening `EU_Retail.ELF` (a `G:\` path that did not exist in that session). That is **not** proof of a working Windows New Game.

### Android — evidence of working gameplay

Captures in `/mnt/HD-2TB/PS3RecompCodex/android-mcp-evidence/`:

- `mcp_screenshot.png` / `mcp_screenshot_after_tap.png`: Splash Hill Act, Sonic + HUD (score/timer/lives) + touch overlays.
- Copy: `docs/evidence/android-splash-hill-gameplay.png`.

This confirms that the pipeline (stage + HUD + input) already existed in this family of builds.

## Step B — Windows on Linux (Wine/Proton)

| Step | Result |
|---|---|
| Wine apt | Not installed at the time |
| Proton 11.0 | Present; RecompLauncher prefix already exists |
| Running `ps3-native-module.exe` through Proton `wine` | Process killed early (SIGKILL); stderr only WineUSB/UIAutomation stubs — no PPU boot in the log |
| Cross-compile | `tools/llvm-mingw/` and the Windows SDK were present; a from-scratch Windows build was **not** finished in that session |
| Official toolchain | `BUILDING.md`: clang-cl + VS2022 + `runtime/windows/build_runtime.ps1` |

**Partial conclusion:** the Windows reference through Proton still had not reproduced menu/New Game. Runtime parity cannot be concluded from that aborted boot.

## Step C — Poco F7 / wireless ADB

| Fact | Detail |
|---|---|
| mDNS discovery | `given_name=POCO F7`, `192.168.70.8:33123`, `_adb-tls-connect._tcp` |
| `adb connect` | Failed — TLS requires prior pairing |
| Pairing port | Not advertised (`_adb-tls-pairing` missing; 5555 refused) |
| Required action | On the phone: Wireless debugging → **Pair device**, then enter host:port + code |

Without pairing, install/logs on the Poco F7 stay blocked. Reference APKs are already on HD-2TB.

## Step D — Comparison (state at the time)

| Component | Windows/Wine | Android/Poco F7 | Native Linux |
|---|---|---|---|
| Startup | Not reproduced in that session | Historical: OK | OK through the menu |
| First-screen audio | — | Historical: OK | Failed (`peak=0`, BE float ~1e-9) |
| Menu | — | — | OK |
| New Game | — | Historical: reaches the stage | BUY_SCREEN, not ZONE11 |
| CRILAYLA D_CMN | — | — | Read; decompress on the host |
| Stage load | — | Splash Hill evidenced | Not observed |
| Gameplay | — | Photographic evidence | Not reached |

## Step E — Proven divergences

### 1. New Game → BUY_SCREEN because `key.edat` did not decrypt (retail)

Measurement in `/tmp/sonic4-inv/clean4/` (binary `ps3-native.pre-spurs-parity`, `PAD_SCRIPT='12:0x0008,16:0x4000'`), **before** the rifkey:

- CPK bursts: `docs/evidence/cpk_bursts_after_newgame.txt` → `BUY_SCREEN`, no `ZONE11_MAP` / `ZONE1_T`.
- ELF: `gsTrial::Init` @ `0x3174c0` (outside the AOT boot_selection) + `/key.edat`.
- `key.edat`: NPD v3, **license=2**, content `EP0177-NPEB00153_00-SONICDL000000000`.
- Old log: `[sceNp] DRM … key.edat` + guest klicensee registered, **without** `[edat] decrypted` — the open continued on ciphertext.

`rap_to_klicensee` (prep) produces the same klicensee as the Proton launcher Prepared tree. With `key.edat.rifkey` beside it, `edat_decrypt_file` returns plaintext and rc=0.

The `/tmp/s4/p` tree had the `.rap` in `exdata/` but **not** the `.rifkey` sidecar (the old `prepare` only installed the RAP). Fixed in:

- `prep/src/prepare.rs` — writes `key.edat.rifkey` during prepare
- `launcher/src/runtime.rs` — regenerates the sidecar at launch if it is missing

**New Game retest with rifkey:** blocked in that session by an immediate SIGKILL (exit 137) on Vulkan launches through the agent/systemd-user — independent of the rifkey. Stage validation remained pending a stable session.

### 2. Muted audio while the music CPK is actively read

- `PortStart` happens; mixer at ~187.5 blocks/s.
- After New Game the runtime **streams** `SOUND/SONICDL_SNG01.CPK` (hundreds of KiB), but `[audio-peak] peak=0.0000`.
- Previous conclusion kept: samples on the port are BE floats of magnitude ~1e-9 **before** the mixer.
- Correlated hypothesis: CRI/SPU/`gsTrial`/audio init share a failure; not refuted.

### 3. Linux `cellSpurs` ≠ Windows/Android (endian/layout)

| Platform | `CellSpursAttribute` | Access |
|---|---|---|
| Windows / Android | `u64` + `_opaque[504]` (guest ABI) | `vm_read32` / `vm_write32` BE |
| Linux (before that session) | host struct with `nSpus` at offset 0 | `GUEST_PTR` + C fields (LE) |

Android `cellSpurs.c/h` == Windows. Linux diverged — a strong regression candidate in the migration.

**Action taken (with backup):**

- Backup: `/tmp/sonic4-inv/backups/cellSpurs.{c,h}.linux-pre-parity`
- Previous binary: `build/linux-runtime-aot/ps3-native.pre-spurs-parity`
- Linux `cellSpurs.c/h` aligned to Windows/Android
- Linux `native_stop.cpp` gained noreturn `ps3_native_stop()` (required by Spurs STRICT)

**Validation:** the Spurs-parity binary still had not completed a stable New Game session on this machine. Spurs parity is **not** certified as the BUY_SCREEN/audio fix.

### 4. Other library differences (sample)

- `cellAudio.c`: Win == Android; Linux diverges (instrumentation / STRICT ownership).
- `edat.c`: Win == Android; Linux used embedded platform keys at that time. DRM `sceNpDrmIsAvailable*` returns `CELL_OK` on both; the difference can appear when `gsTrial` **reads** `key.edat`.
- `cellSaveData.c`: Linux already aligned on AutoLoad2 (no NODATA→OK); that does not explain the black screen with an existing save.

### 5. CRILAYLA

`D_CMN_WIN` (652 B) and `D_CMN_MSG_US` (30728 B) are read and decompress on the host (frame + YES/NO/OK). They do not by themselves explain the missing `ZONE11`; they are the dialog chrome **before** `BUY_SCREEN`.

## Step F — Fix

**Applied (retail licence + data location):**

1. `prep` now writes `USRDIR/key.edat.rifkey` (and the HDD mirror) from the RAP.
2. The launcher, in `launch_game`, creates the sidecar if it is missing.
3. Test tree `/tmp/s4/p` already has `.rifkey` + `.dec`.
4. **`cellGameContentPermit`:** stopped creating an empty `PS3_VFS_ROOT/game/<id>/USRDIR`; uses `content_root()` (`PS3_HDD0_ROOT/game/...`), where `data.cpk`/`key.edat` live.
5. **Launcher:** stops deleting `PS3_GAMEDATA_ROOT`; sets `Prepared/state/gamedata`.
6. **`sceNpDrmIsAvailable*`:** calls `edat_resolve` on `key.edat`.
7. **`cellFs` `/dev_hdd0`:** maps to `$PS3_HDD0_ROOT`. The launcher also links `state/gamedata/dev_hdd0/game` → `../../dev_hdd0/game` and mirrors `key.edat.dec` into the disc USRDIR.

**State after the location fix (2026-12-18 ~03:48):** `AUDIO_KEY=OK`, `ContentPermit` → game-data, `data.cpk`/`key.edat` open under `/dev_hdd0/game/NPEB00153/USRDIR/`, **no** `BUY_SCREEN`. After New Game, `audio-peak=0` and `busy=11069908` (`DM_SND_BGM_PLAYER_MAIN`) remain; `ZONE11_MAP` is still not requested. Host CPK location is aligned; the remaining lock is after the path (BGM/CRI/SPU), not an empty USRDIR.

Pending at the time: Poco F7 ADB pair; Wine/Proton Windows; certify Spurs/BGM **after** the retail path.

## Preserved binaries

| File | Notes |
|---|---|
| `ps3-native.pre-autoload2-2340ce73` | Title OK; old AutoLoad2 |
| `ps3-native.pre-fslr` | Pre FS-LR |
| `ps3-native.pre-spurs-parity` | Pre Spurs alignment |
| `ps3-native` (then current) | Spurs-parity + `ps3_native_stop` |

## External blockers

1. **Wireless ADB:** Poco F7 visible; TLS pairing still required.
2. **System Wine:** not installed in that session; Proton was available but the Windows boot still failed.
3. Weekly model quota was exhausted during the investigation.

## Audio ↔ stage hypothesis

| Evidence for | Evidence against / nuance |
|---|---|
| Both fail on Linux while the menu works | BUY_SCREEN is a **game-flow** diversion, not only “broken audio” |
| Song CPK is read after New Game with peak 0 | The stage is never requested — failure before the stage walker |
| CRI/SPU/Spurs/edat/trial share an init stack | Spurs-parity still had not proven a joint cure |

**Status:** correlated through init/CRI/trial until proven otherwise; the target fix is to recover the retail flow (the stage), not to mask the framebuffer.

## Appendix — Linux reproduction command

```bash
export DISPLAY=:0 PS3_VERBOSE=0 \
  PS3_VFS_ROOT=/tmp/s4/p/runtime_disc_root \
  PS3_HDD0_ROOT=/tmp/s4/p/state/dev_hdd0 \
  PS3_GAMEDATA_ROOT=/tmp/s4/p/state/gamedata \
  PS3_VIDEO_RES=1080p \
  PS3RECOMP_GRAPHICS_BACKEND=vulkan \
  PS3RECOMP_VK_WINDOW=1 PS3RECOMP_VK_WIDTH=1920 PS3RECOMP_VK_HEIGHT=1080 \
  PS3RECOMP_VK_GUEST_PROGRAMS=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILES=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE10=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE9=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE5=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE7=1 \
  PAD_SCRIPT='12:0x0008,16:0x4000' \
  FS_READ_ALL=1 PS3_FSLOG_READS=3 \
  PS3_STDIO_UNBUFFERED=1
./build/linux-runtime-aot/ps3-native /tmp/s4/p/self/EU_Retail.ELF
```
