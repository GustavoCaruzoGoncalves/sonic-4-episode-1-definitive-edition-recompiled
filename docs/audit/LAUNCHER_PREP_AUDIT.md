# Exhaustive Code Audit: `sonic4-integrated/launcher`, `sonic4-integrated/prep`, Commit `d02d7fa`, and Runtime Env-Var Wiring

Every source file in `launcher/` (`Cargo.toml`, `build.rs`, `.cargo/config.toml`, `packaging/*`, `src/**`), `prep/` (`Cargo.toml`, `src/**`, `examples/*`), and `.github/workflows/*` was read in full and cross-checked against `runtime/linux/ps3-native/` and `runtime/windows/ps3-native/`.

---

## Executive Summary — Critical Blockers Discovered

1. **Guaranteed Panic on Every Game Import (`prep/src/prepare.rs:331-339` + `launcher/src/pipeline.rs:444-445`)**:
   Commit `d02d7fa` moved `let elf = decrypt_eboot_file(...)` inside `if let Some(keys) = keys { ... }` and replaced `PreparedGame.elf_sha256` with `"".to_string()` and `self_key_revision` with `0`. Immediately afterward, `launcher/src/pipeline.rs:444-445` slices `&game.elf_sha256[..12]` and `&game.elf_sha256[game.elf_sha256.len() - 8..]`, **panicking with index-out-of-bounds (`range end index 12 out of range for slice of length 0`) on 100% of imports** (and even if it didn't panic, `manifest.json` and `InstalledGameRecord.elf_sha256` would record `""`, breaking `test_end_to_end_pipeline_with_user_files` at `main.rs:175` and integrity verification at `ui/games.rs:295`).
2. **Broken Compilation Across Windows, `sonic4-prep` CLI, and Android FFI (All 4 CI Workflows Broken)**:
   - **Windows `Cargo.toml` (`launcher/Cargo.toml:31`)**: `windows-sys` was marked `optional = true` with **no `[features]` activation and not under `[target.'cfg(windows)'.dependencies]`**, causing `unresolved import windows_sys` across `hardware.rs`, `runtime.rs`, `zip_import.rs`, `updater/http.rs`, and `updater/install.rs` on Windows.
   - **Windows `hardware.rs` (`launcher/src/hardware.rs:793-803`)**: A stray copy-pasted `#[cfg(target_os = "windows")] fn classify_winhttp(code: u32) -> NetError` was left at the bottom of `hardware.rs` where `NetError` is not in scope (`cannot find type NetError`).
   - **Windows `updater/http.rs` (`launcher/src/updater/http.rs:371` & `581`)**: `classify_winhttp` is defined **twice** in the same module under `#[cfg(target_os = "windows")]` (`E0428: defined multiple times`).
   - **Windows `input.rs` (`launcher/src/input.rs:163-174`)**: The `#[cfg(not(target_os = "linux"))]` `ControllerSnapshot { ... }` literal is missing the 7 new fields added in `d02d7fa` (`guid`, `raw_lx`, `raw_ly`, `raw_rx`, `raw_ry`, `event_hz`, `poll_age_ms`) and has no `..Default::default()` (`E0063`).
   - **`prep` CLI (`prep/src/bin/sonic4-prep.rs:56, 64`)**: Still passes `&keys` instead of `Some(&keys)` to `prepare::inspect_pkg`, breaking `.github/workflows/quality.yml` (`cargo test --locked --release` in `prep`).
   - **Android JNI (`android/prepffi/src/lib.rs:101`)**: Still passes `&keys` instead of `Some(&keys)` to `prepare::prepare_file`, breaking `.github/workflows/android.yml`.
3. **Commit `d02d7fa` Inverted SDL2 Controller Y-Axis Backwards + `u8` Overflow (`cellPad.c:552-562` / `748-754`)**:
   - SDL2 `SDL_GameControllerGetAxis` already uses `-32768 = UP, +32767 = DOWN`, which **already matched** PS3 `cellPad` (`0 = UP, 128 = center, 255 = DOWN`). Unlike XInput (`+32767 = UP`), SDL2 did **not** need Y inversion.
   - Adding `invert_y = 1` in `d02d7fa` inverted Y backwards on Linux, Windows SDL2, and Android, **and** introduced an integer overflow at full-up deflection: when `raw = -32768` (full UP), `val = 0`, `256 - val = 256`, and `(u8)256` wraps to **`0`**! Thus pushing the stick 99% up outputs `255` (full DOWN), and hitting 100% up (`-32768`) snaps instantaneously from `255` (DOWN) to `0` (UP). (Same `(uint8_t)((-(-32768) + 32768) >> 8) == (uint8_t)256 == 0` wrap exists in untracked `runtime/linux/ps3-native/src/native_input.cpp:94,96`.)
4. **`runtime/linux/` Is Completely Untracked in Git**:
   - `d02d7fa`'s commit message lists `runtime/linux/ps3-native/external/ps3recomp/libs/video/rsx_opengl_backend.c`, `runtime/linux/.../cellPad.c`, and `runtime/linux/ps3-native/src/native_input.cpp` under "Files changed", **none of which are in `d02d7fa`** because `runtime/linux/` is untracked (`?? runtime/linux/`). Also **no Linux CI workflow or Linux packaging script exists** in `.github/workflows/` or `launcher/packaging/`.
5. **Dangerous Linux Auto-Updater Behavior (`launcher/src/updater/*`)**:
   - On Linux, the updater hardcodes `Sonic4RecompLauncher_Windows_x64_v{version}.zip`, requires `Sonic4RecompLauncher.exe` and `Runtime/ps3-native-module.exe`, spawns a helper with a no-op `wait_for_pid`, writes Windows `.exe` binaries into the Linux install folder, closes the Linux launcher, and attempts `Command::new(".../Sonic4RecompLauncher.exe").spawn()`.

---

## Part 1: Commit `d02d7fa` Claim-by-Claim Verification

### 1.1 Commit Message vs Actual Git Tree
- **Claim**: Modified `runtime/linux/.../rsx_opengl_backend.c`, `runtime/linux/.../cellPad.c`, `runtime/linux/ps3-native/src/native_input.cpp`.
- **Actual**: `git show --stat d02d7fa` contains **0 files** under `runtime/linux/` (`runtime/linux/` is untracked). In the untracked working tree, `rsx_opengl_backend.c:265-271, 546-550, 2062-2142` does load and call `pglGenSamplers`, `pglDeleteSamplers`, `pglSamplerParameteri/f/fv`, and `pglBindSampler` properly, though `GL_PROC_LIST` (`lines 234-238`) also redundantly lists them under `#ifndef __linux__` where `decl` would collide with `pgl*` naming convention on Windows if `rsx_opengl_backend.c` were shared back.
- Also untracked: `prep/examples/mk_rifkey.rs:1-18` contains hardcoded developer paths (`/home/gustavo/Downloads/sonic4recomp.keys` and `/tmp/s4/...`) and must not be committed.

### 1.2 Optional Keys (`prep/src/prepare.rs`, `prep/src/pkg.rs`, `launcher/src/game_format/mod.rs`, `launcher/src/pipeline.rs`, `launcher/src/runtime.rs`)
- **`prep/src/pkg.rs:15`**: Added `#[derive(Default)]` to `PkgHeader`. No bug in `pkg.rs` itself, except `prepare.rs:124-127` uses `PkgHeader { content_id, ..Default::default() }` when `keys.is_none()`, zeroing `revision`, `pkg_type`, `item_count`, `data_offset`, `data_size`, `iv` instead of preserving the already-read `header`!
- **`prep/src/prepare.rs:331-339` (CRITICAL BUG)**:
  - Because `let elf = decrypt_eboot_file(...)` was moved into `if let Some(keys) = keys { ... }` (`line 272`), `elf` went out of scope at `line 326`. Whoever edited `prepare.rs` filled in `elf_sha256: "".to_string(), self_key_revision: 0` at `lines 336-337`!
  - `launcher/src/pipeline.rs:444-445` immediately executes `&game.elf_sha256[..12]`, causing an **unconditional thread panic** at 86% progress on every import.
- **`prep/src/prepare.rs:186-194` & `242-254`**: Added `decrypt_eboot_with_keys` (unused dead function) and `prepare_with_keys`, while breaking `inspect_pkg` / `prepare_file` signatures for `prep/src/bin/sonic4-prep.rs:56,64` and `android/prepffi/src/lib.rs:101`.
- **`launcher/src/game_format/mod.rs:29-61`**:
  - `inspect_game_source(path, keys: Option<&KeyStore>)` works without keys (reads unencrypted PKG header) and sets `app_version = "—"`, `file_count = header.item_count`. Note: when `keys` is `None`, `missing_files` stays empty even if the PKG is corrupt/missing `data.cpk`, deferring full table validation to `run_pipeline`.
- **`launcher/src/pipeline.rs:256-270` vs `433-436`**:
  - `run_pipeline` allows `keys = None` if `req.keys_file` is not a file (`lines 256-270`), runs ZIP extraction (`lines 283-328`), PKG header inspection (`line 338`), RAP validation and writes `.rap` into `License/` (`lines 360-381`), hashes the entire multi-hundred-MB `.pkg` (`sha256_file` at `line 383`), creates staging dirs (`lines 385-396`), and **only at line 435** returns `Err("Arquivo de chaves necessário para importar o jogo pela primeira vez...")`!
  - Meanwhile, `ui/import_wizard.rs:774` (`let can_run = app.wizard.keys.is_some() && ...`) still strictly requires `keys.is_some()` in the UI before starting import anyway, so the `keys == None` branch in `pipeline.rs` is dead/unreachable from the UI.
- **Claim: *"Keys only required for initial import/decryption, not for launching prepared games"* — FALSE ON WINDOWS**:
  - **Linux runtime (`runtime/linux/.../edat.c:306-308`, `sdata_decrypt.h:133`)**: Has `EDAT_KEY_0` / `EDAT_KEY_1` compiled into the C source and uses the `key.edat.rifkey` sidecar written during `prepare`, plus primes `edat_resolve` inside `sceNpDrmIsAvailable` (`sceNp.c:433-444`). So Linux **can** launch prepared games without a keys file. (Note: having `EDAT_KEY_0` hardcoded in `runtime/linux` violates the repo's zero-keys policy if `runtime/linux` is ever tracked and its hash is in `tools/security/known_key_hashes.txt`!)
  - **Windows runtime (`runtime/windows/.../edat.c:310-355`, `sdata_decrypt.h:26,133-136`, `ps3_user_keys.h:29-31`)**: `EDAT_KEY_0`, `EDAT_KEY_1`, `NP_OMAC_KEY_2`, and `SDAT_KEY` are **NOT** compiled into the Windows runtime; `edat_load_keys()` reads them **at game launch** via `getenv("PS3RECOMP_KEYS_FILE")`! If the user launches a prepared game on Windows without `keys_file` configured (or after moving/deleting the keys file) and `key.edat.dec` has not already been cached, `edat_load_keys()` fails and `key.edat` cannot be decrypted (leaving the game stuck in DEMO / `AUDIO_KEY=FAIL` / black New Game)!
  - **Missing validation in `prep/src/keys.rs:135-148`**: `KeyStore::missing_entries()` checks `[PKG_AES_KEY, RAP_KEY, RAP_PBOX, RAP_E1, RAP_E2, NP_KLIC_KEY, appldr NPDRM]`, **never checking `[EDAT_KEY_0]`, `[EDAT_KEY_1]`, `[NP_OMAC_KEY_2]`, `[SDAT_KEY]`** which Windows `edat.c` requires at runtime!

### 1.3 Linux Hardware Detection (`launcher/src/hardware.rs`)
Every Linux helper added in `d02d7fa` has concrete bugs:
1. **`hardware.rs:793-803` (Windows Compile Error)**: Stray `classify_winhttp(code: u32) -> NetError` pasted into `hardware.rs`.
2. **`read_xrandr_resolution()` (`hardware.rs:198-231`)**:
   - Line `216-218`: On `"HDMI-1 connected primary 1920x1080+0+0 ..."`, returns `"1920x1080+0+0"` without stripping `+0+0` (unlike line `225`).
   - Lines `221-228`: Fallback matches the **first** mode line starting with a digit regardless of whether that connector is active or has `*` (current mode). If an unconnected/disabled output or higher non-active mode appears before an active one without `+` on the first pass, it reports the wrong resolution.
3. **`read_xrandr_refresh()` (`hardware.rs:234-275`)**:
   - Runs `xrandr --verbose`, where `*current` appears on `"1920x1080 (0x48) 148.500MHz +HSync +VSync *current +preferred"`.
   - Line `248`: Checks `field.ends_with("Hz")` on that line — `"148.500MHz"` ends with `"Hz"`, strips `"Hz"` -> `"148.500M"`, fails `.parse::<u32>()`. Even if it reached `"60.00Hz"` two lines below (`v: height ... clock 60.00Hz`), `"60.00".parse::<u32>()` fails on the decimal point!
   - Lines `259-272`: Fallback looks for `trimmed.contains('x')` and parses a field with `'.'` as `f32`, which in `xrandr --verbose` hits `"148.500MHz"` and fails. **Result: always returns hardcoded `Some(60)` even on 120/144/165/240 Hz displays.**
4. **`read_drm_sysfs_resolution()` (`hardware.rs:278-311`) — 100% Dead/Broken**:
   - Line `284`: `if !name_str.starts_with("card") || name_str.contains('-') { continue; }` **skips every DRM connector** (`card0-DP-1`, `card0-HDMI-A-1`, `card0-eDP-1`), inspecting only `card0`, where `device/status`, `edid`, and `modes` do **not** exist in Linux sysfs (`status`, `edid`, `modes` live on `card0-<CONNECTOR>/status`, etc.). Always returns `("", 60, "")`, so native Wayland sessions without `xrandr` always show `"Desconhecida @ 60 Hz"`.
5. **`parse_edid_mode()` (`hardware.rs:314-331`) — Corrupt Bit Math**:
   - Reads `u16::from_le_bytes([edid[58], edid[59]]) & 0x0FF0` and `[edid[60], edid[61]] & 0x0FF0` and shifts `>> 4` (max value `255`!). Per VESA EDID 1.3/1.4 DTD at offset 54: Horizontal Active is `edid[56] | (((edid[58] >> 4) as u16) << 8)` and Vertical Active is `edid[59] | (((edid[61] >> 4) as u16) << 8)`.
6. **`read_linux_gpu_name()` (`hardware.rs:334-356`) — Always Fails**:
   - `/sys/class/drm/card0/device/vendor` contains `"0x10de\n"`. Line `346` calls `u32::from_str_radix(s.trim(), 16)` **without `.trim_start_matches("0x")`**, which always returns `Err`, so `primary_adapter` on Linux without Vulkan always falls back to `"GPU Linux"`.
7. **`detect_linux_vulkan_gpus()` (`hardware.rs:381-565`)**:
   - Works on x86_64 Linux (`VkPhysicalDeviceProperties` offsets `568`, `672`, `676` and `VkPhysicalDeviceFeatures` indices `6`, `19` match SysV x86_64 ABI as well as Win64), though it duplicates ~180 lines verbatim from `detect_windows_vulkan_gpus()`.

### 1.4 Linux Input Detection (`launcher/src/input.rs` & `launcher/src/ui/audio_input.rs`)
1. **Windows Compile Error (`input.rs:163-174`)**: Missing 7 struct fields in `ControllerSnapshot` initializer on non-Linux targets.
2. **30 Hz `SDL_GameController` Refcount Leak (`input.rs:348-378`)**:
   - `SdlGamepads::refresh()` runs on every UI poll (every 33 ms when connected). It loops `0..SDL_NumJoysticks()` and calls `SDL_GameControllerOpen(index)` **before** checking if the controller is already open (`let already = self.pads.iter().any(|(open, _, _)| *open == pad); if already { continue; }`).
   - In SDL2, every `SDL_GameControllerOpen` increments `controller->ref_count`. Because `continue` skips `SDL_GameControllerClose(pad)`, `ref_count` leaks by +30/sec (+1,800/min), so unplugging a controller (which calls `close` once at `line 346`) **never closes or releases the device**.
3. **Misleading UI Empty-State & Windows Telemetry Labels (`ui/audio_input.rs:173-177, 247-261`)**:
   - When 0 controllers are detected on Linux, `ui/audio_input.rs:174` displays `"Nenhum controle em /dev/input/js*"`. However, `input.rs` does **not** scan `/dev/input/js*`; it `dlopen`s `libSDL2-2.0.so.0` and filters by `SDL_IsGameController(index) != 0` (evdev `/dev/input/event*` + SDL GameControllerDB). If `libSDL2-2.0.so.0` is absent or a generic `/dev/input/js0` pad lacks an SDL GameController mapping, it silently reports `"Nenhum controle em /dev/input/js*"`.
   - When a controller is connected on Windows, `ui/audio_input.rs:248-260` unconditionally displays `"SDL bruto LX +0 LY +0 RX +0 RY +0"` and `"Eventos: 0 Hz • idade da leitura: 0.0 ms"` even though Windows uses XInput!
   - On Linux, `poll_age_ms` (`input.rs:256, 260`) measures `sdl.last_poll.elapsed()` (time since previous `egui` frame ~33 ms), **not** kernel event age.
4. **Unnecessary DLL probes on Linux (`input.rs:116-127`)**: `XInputPoller::new()` attempts `Library::new("xinput1_4.dll")`, etc. unconditionally on Linux before returning `None`.

---

## Part 2: Windows vs Linux Launcher Parity & UI-to-Runtime Wiring

### 2.1 Initialization, Icons & Welcome Screen (`main.rs`, `build.rs`, `app.rs`, `ui/welcome.rs`)
- **Window Icon**: `build.rs` embeds `.ico` into PE resources on Windows (`build.rs:19` — note `d02d7fa` changed `env::var("CARGO_CFG_TARGET_OS") == Ok("windows")` to `cfg!(target_os = "windows")`, which broke cross-compiling Windows from Linux!). `main.rs:24,31` sets `egui::IconData` dynamically for runtime window decoration (works on X11; Wayland ignores client-set window icons unless a `.desktop` file is installed — no `.desktop` file or Linux packaging exists).
- **`Cargo.toml:6`**: Package description still says `"Native Windows Recompilation Launcher"`.
- **Welcome Screen (`ui/welcome.rs`)**: Properly adapts badge (`"LINUX NATIVE PORT"` vs `"WINDOWS NATIVE RECOMPILATION"`) and subtitle (`Vulkan/OpenGL` on Linux vs `Vulkan` on Windows — note Windows also supports OpenGL now, so `ui/welcome.rs:157` is slightly stale on Windows). Displays GPU, Vulkan operational badge, and monitor resolution/Hz (affected by the Linux `hardware.rs` bugs above).

### 2.2 Game Detection & Import Wizard (`ui/import_wizard.rs`, `pipeline.rs`, `game_format/*`, `ui/games.rs`)
- **Drag & Drop (`app.rs:200-235`)**: `.zip` -> `set_zip`, `.rap` -> `set_rap`, `.pkg` -> `set_source`, anything else -> treated as `keys` file! (Minor UX trap: dragging an `.iso`, `.sfo`, `.elf`, or `.txt` opens the Import Wizard and shows a keys parse error.)
- **ZIP Import (`game_format/zip_import.rs`)**: Strong ZIP-slip, symlink, duplicate-entry, zip-bomb, 2 GiB cap, and free-disk-space (`statvfs` on Linux, `GetDiskFreeSpaceExW` on Windows) checks.Note: `statvfs` (`zip_import.rs:582`) requires `temp_dir` to already exist (which `fs::create_dir_all(temp_dir)` at `line 459` ensures).
- **Manual PKG + RAP Import (`ui/import_wizard.rs`)**: Works identically on Windows & Linux **except** for the fatal `prepare.rs:336` empty `elf_sha256` panic in `pipeline.rs:444`.
- **Runtime Error Message in Review Step (`ui/import_wizard.rs:759`)**: Hardcodes Windows backslash `"Runtime não encontrado: a pasta Runtime\\ deve estar ao lado do launcher."` on Linux too.
- **Sibling Shared Libraries (`pipeline.rs:473-489`, `runtime.rs:114-142`)**: Copies `Runtime/*.dll` to `Prepared/runtime/`, but **ignores `Runtime/*.so*`** on Linux.
- **Backup Handling (`pipeline.rs:536-543`)**: Re-importing moves previous `Prepared/` to `Backups/NPEB00153_backup_<timestamp>` after copying `savedata` and `gamedata` forward. Works on both OSes (never auto-pruned).
- **Manage Games (`ui/games.rs`)**:
  - **Bug 1 (`ui/games.rs:285`)**: `verify_installation` hardcodes `"ps3-native-module.exe ausente"` on Linux instead of `ps3-native`.
  - **Bug 2 (`runtime.rs:95-110` vs `ui/games.rs:287-322` — State Corruption)**: `launch_game` auto-overwrites `Prepared/runtime/<exe>` when `Runtime/<exe>` is newer/different size, **without updating `InstalledGameRecord.runtime_exe_sha256`**. Clicking `"Verificar Integridade"` afterward flags `"SHA-256 do runtime divergiu do manifesto"` and **permanently sets `status = PreparationFailed` in `launcher_config.toml`**, locking the user out of launching the game!
  - **Bug 3 (`ui/games.rs:326-369` vs `runtime.rs:256`)**: `"Substituir Licença .RAP"` copies the `.rap` file but **does not update or delete `key.edat.rifkey` or `key.edat.dec`**, and `runtime.rs:256` only generates `key.edat.rifkey` if `!side.is_file()`. A bad `.rifkey` is never replaced.
  - **Bug 4 (`ui/games.rs:189-212`)**: `"Alterar Diretório de Dados..."` updates `app.paths`, but leaves `app.logger`, `app.updates.updates_dir`, and every absolute path inside `app.config.installed_games` pointing to the old directory.

### 2.3 Graphics Settings (`ui/graphics.rs`, `config.rs`, `runtime.rs`)
Detailed audit of every widget in `ui/graphics.rs`:
1. **Page Subtitle (`ui/graphics.rs:23`)**: Hardcodes `"O MSAA por hardware desta versão Linux ainda desenha em um alvo de 1 amostra..."` unconditionally on **Windows** too (missing `#[cfg]`).
2. **`GraphicsConfig::summary_line()` (`config.rs:483`)**: Hardcodes `"Vulkan • ..."` even when `backend == GraphicsBackendChoice::OpenGL`.
3. **Presets (`Performance`, `Balanced`, `Quality`, `Ultra`, `Custom`)**: Apply resolution, `ps3_video_res`, `anisotropic_filter`, `present_mode`, `gpu_sync_strict`, `draw_batch_full_barrier`, etc. Note: `apply_preset` does **not** reset RPCS3 extended toggles (`anti_aliasing`, `shader_mode`, `shader_quality`, `WCB/WDB/RCB/RDB`, `strict_rendering_mode`, `multithreaded_rsx`, `aspect_ratio`? It resets `aspect_ratio` & `output_filter`, but not `anti_aliasing` or `WCB/RCB/...`).
4. **MangoHud (`ui/graphics.rs:70-103`, `runtime.rs:552-573`, Linux-only)**:
   - Sets `MANGOHUD=1`, `LD_PRELOAD=/usr/$LIB/mangohud/libMangoHud.so`, and optional `MANGOHUD_CONFIGFILE`.
   - Does **not** verify whether MangoHud is installed; if absent, `ld.so` logs an `ERROR: ld.so: object ... cannot be preloaded` to `stderr.log` silently. Also preloading `libMangoHud.so` unconditionally for Vulkan (which uses MangoHud's Vulkan layer via `MANGOHUD=1`) is unnecessary and fragile on distros/Flatpaks where MangoHud lives outside `/usr/$LIB/mangohud/`.
5. **Renderer (`Vulkan` / `OpenGL 3.3 Core`)**: Sets `PS3RECOMP_GRAPHICS_BACKEND=vulkan|opengl`. Wired on **both** Windows (`templates/project/main.cpp:168`) and Linux (`src/launcher.cpp:101`).
6. **Vulkan GPU Selection (`PS3RECOMP_VK_DEVICE`)**: Wired on **both** Windows (`rsx_vulkan_backend.c:435`) and Linux (`rsx_vulkan_backend.c:423`) via substring match. Correctly greyed out when OpenGL is selected.
7. **PS3 Video Out Resolution (`PS3_VIDEO_RES`)**:
   - **INVERTED PLATFORM PARITY BUG**: `ui/graphics.rs:254` disables this dropdown only for OpenGL with tooltip `"O runtime atual não lê PS3_VIDEO_RES"` when disabled, and `"Controla PS3_VIDEO_RES (cellVideoOut)"` when Vulkan is selected.
   - In reality: **Linux `cellVideoOut.c:37` DOES read `PS3_VIDEO_RES` (for BOTH Vulkan AND OpenGL!)**, whereas **Windows `cellVideoOut.c` DOES NOT READ `PS3_VIDEO_RES` AT ALL (hardcoded to 720p for BOTH Vulkan and OpenGL!)**!
8. **Target Resolution (`width` × `height` — `PS3RECOMP_VK_WIDTH/HEIGHT`, `PS3RECOMP_GL_WIDTH/HEIGHT`)**:
   - Wired on **both** Windows and Linux for initial window + offscreen render target size!
   - Note on `runtime.rs:607, 647-662`: Background Win32 `resize_game_window()` runs on Windows when `Windowed` and `(w, h) != (1280, 720)` (note: if OpenGL is active on Windows, `EnumWindows` resizes the Win32 `ps3recomp_opengl` window too; on Linux `resize_game_window` returns `false`, which is fine because Linux `launcher.cpp:262-267` already passes `width`/`height` directly to `SDL_CreateWindow`).
9. **Display Mode (`Windowed` / `BorderlessFullscreen` — `PS3RECOMP_FULLSCREEN`, `PS3RECOMP_VK_FULLSCREEN`)**:
   - Wired on **both** Windows and Linux for **both** Vulkan and OpenGL (`SDL_WINDOW_FULLSCREEN_DESKTOP` on Linux; Win32 `WS_POPUP` borderless on Windows).
10. **Aspect Ratio (`PS3RECOMP_ASPECT_RATIO`)**:
    - Read **only** by `rsx_opengl_backend.c` (on both Linux `:897` and Windows `:793`). Ignored by `rsx_vulkan_backend.c` on both platforms (the UI hover tooltip at `ui/graphics.rs:367` accurately documents this, though the dropdown stays enabled under Vulkan).
11. **Output Scaling Filter (`PS3RECOMP_VK_OUTPUT_FILTER`)**:
    - Read **only** by `rsx_opengl_backend.c` (on both Linux `:895` and Windows `:791`). Ignored by `rsx_vulkan_backend.c` on both platforms (documented in hover tooltip at `ui/graphics.rs:399`, though enabled under Vulkan).
12. **Anisotropic Filtering (`PS3RECOMP_VK_ANISO`, `PS3RECOMP_GL_ANISO`)**:
    - Wired on **both** Windows and Linux in **both** Vulkan and OpenGL.
13. **Present Mode / VSync (`RSX_VK_PRESENT_MODE`)**:
    - Wired on **both** Windows and Linux in **both** Vulkan (`mailbox|fifo|immediate`) and OpenGL (`fifo` -> swap interval `1`, `immediate`/`mailbox` -> `0`).
14. **Strict GPU Sync (`RSX_VK_SYNC`)**:
    - **Windows Vulkan**: Wired (`rsx_vulkan_backend.c:5568`).
    - **Linux Vulkan**: **NOT IMPLEMENTED / IGNORED** (`RSX_VK_SYNC` does not exist in `runtime/linux`). UI checkbox is enabled on Linux but does nothing!
15. **Vulkan Draw Batching (`VK_DRAW_BATCH`)**:
    - Wired on **both** Windows (`:5422`) and Linux (`:4378`).
16. **Full Barrier Between Batches (`VK_DRAW_BATCH_FULL_BARRIER`)**:
    - **Windows Vulkan**: Wired (`rsx_vulkan_backend.c:5883`).
    - **Linux Vulkan**: **NOT IMPLEMENTED / IGNORED**. UI checkbox is enabled on Linux (and toggled by `Ultra` preset) but does nothing!
17. **Direct Present (`PS3RECOMP_VK_DIRECT_PRESENT`)**:
    - Wired on **both** Windows (`:2626`) and Linux (`:2318`).
18. **Guest SPIR-V Shaders (`PS3RECOMP_VK_GUEST_PROGRAMS`, `PS3RECOMP_GL_GUEST_PROGRAMS`)**:
    - Wired on **both** Windows and Linux for **both** Vulkan and OpenGL.
19. **FPS Telemetry Logging (`PS3RECOMP_VK_FPS`, `PS3RECOMP_GL_FPS`)**:
    - Wired on **both** Windows and Linux for **both** Vulkan and OpenGL (logs to `stderr.log`).
20. **Extra Frame Wait Slider (`frame_wait_ms` 0..=33 ms -> `PS3_FRAME_WAIT`) (`ui/graphics.rs:645-657`, `runtime.rs:536-538`)**:
    - **COMPLETELY BROKEN / NO-OP ON BOTH WINDOWS AND LINUX!**
    - On **Linux**: `PS3_FRAME_WAIT` is not read anywhere in `runtime/linux`.
    - On **Windows** (`templates/project/main.cpp:320`): `const char* e = getenv("PS3_FRAME_WAIT"); frame_wait_hi = (e && strcmp(e, "coarse") == 0) ? 0 : 1;` — it **only** checks for the literal string `"coarse"`, never parsing integer milliseconds! Passing `"1"`..`"33"` from the UI slider has **zero effect**!
21. **Vulkan Pipeline Cache on Disk + Clear Cache Button (`PS3RECOMP_VK_PIPELINE_CACHE`)**:
    - **Windows Vulkan**: Wired (`rsx_vulkan_backend.c:6081`).
    - **Linux Vulkan**: **NOT IMPLEMENTED / IGNORED** (`PS3RECOMP_VK_PIPELINE_CACHE` is never read in `runtime/linux`). On Linux, `ps3recomp_pipeline.cache` is never created, so clicking `"Limpar Cache"` always toasts `"Nenhum arquivo de cache de pipeline encontrado."`.
22. **Anti-Aliasing (`PS3RECOMP_VK_MSAA`, `PS3RECOMP_GL_MSAA`)**:
    - **Windows**: Wired in both Vulkan (`rsx_vulkan_backend.c:6364`) and OpenGL (`rsx_opengl_backend.c:752`).
    - **Linux**: Wired in **OpenGL** (`rsx_opengl_backend.c:856`), **stub/log-only in Vulkan** (`rsx_vulkan_backend.c:4854` logs `"this Linux render target is still 1 sample"`).
23. **Shader Mode (`PS3RECOMP_VK_SHADER_MODE`)**:
    - **Windows Vulkan**: Wired (`rsx_vulkan_backend.c:6415`, async 4-worker pool vs sync).
    - **Linux Vulkan**: **NOT IMPLEMENTED / IGNORED** (dropdown is active on Linux when Vulkan is selected, but `runtime/linux` never reads `PS3RECOMP_VK_SHADER_MODE`).
24. **Shader Quality (`PS3RECOMP_VK_SHADER_QUALITY`)**:
    - Wired on **both** Windows and Linux in **both** Vulkan and OpenGL (controls sampler trilinear/mipmap + LOD bias; Windows Vulkan additionally uses it in `rsx_shader_spirv.cpp:70` and sample shading).
25. **RPCS3 RSX Buffer & Threading Checkboxes (`WCB`, `WDB`, `RCB`, `RDB`, `Strict Rendering Mode`, `Multithreaded RSX`)**:
    - **Windows**: Wired (`PS3RECOMP_RSX_WCB/WDB/RCB/RDB` in `rsx_draw_engine.c:4903-4906`, `PS3RECOMP_RSX_STRICT` in `rsx_draw_engine.c:3318` & `rsx_vulkan_backend.c:6325`, `PS3RECOMP_RSX_MT` in `rsx_present_thread.h:78`). Note: `WCB/WDB/RCB/RDB/Strict` stay enabled in the UI when OpenGL is selected, even though `PS3RECOMP_RSX_STRICT` only affects `rsx_draw_engine.c` + Vulkan.
    - **Linux**: **ALL SIX ARE COMPLETELY UNIMPLEMENTED / IGNORED IN `runtime/linux`!** Every one of those 6 checkboxes is enabled and clickable in the Linux UI, saved to config, shown in `summary_line()`, and exported as env vars, **with zero code reading them in `runtime/linux`**.

### 2.4 Audio & Input Settings (`ui/audio_input.rs`, `config.rs`, `runtime.rs`)
1. **Enable Audio (`!audio.enabled` -> `PS3_NO_AUDIO=1`)**: Wired on **both** Windows (`cellAudio.c:1051`) and Linux (`cellAudio.c:877`).
2. **Mute (`audio.muted` -> `PS3_MUTE=1`)**: Wired on **both** Windows (`cellAudio.c:458`) and Linux (`cellAudio.c:216, 399`).
3. **Buffer / Latency Slider (`audio.buffer_ms` 0..=120 -> `PS3_AUDIO_BUF_MS`)**: Wired on **both** Windows (`cellAudio.c:339`, clamped 8..200 ms) and Linux (`cellAudio.c:302`).
4. **Experimental Downmixer (`audio.downmixer_enabled` -> `PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1=1|0`)**:
   - **Windows**: Wired (`cellAvconfExt.c:255`).
   - **Linux**: **NOT READ / IGNORED** (`cellAvconfExt.c` on Linux does not read `PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1`).
5. **Audio UI Note (`ui/audio_input.rs:69`)**: Hardcodes `"use o mixer de volume do Windows"` on Linux too.
6. **Enable Keyboard (`!input.keyboard_enabled` -> `PAD_NO_KEYBOARD=1`)**: Wired on **both** Windows (`cellPad.c:318`) and Linux (`cellPad.c:307`).
7. **Enter / Confirm Button (`input.enter_button` -> `PS3_ENTER_BUTTON=cross|circle`)**:
   - **Windows**: Wired (`cellSysutil.c:481`, under `#ifdef PS3_NATIVE_STRICT`).
   - **Linux**: **NOT READ / IGNORED**! Linux `cellSysutil.c:429-430` hardcodes `v = CELL_SYSUTIL_ENTER_BUTTON_ASSIGN_CROSS;` and never calls `getenv("PS3_ENTER_BUTTON")`! Selecting `"Circle (O / B) — Padrão Japonês"` in the Linux launcher UI has **zero effect**.

### 2.5 Paths, Directories, Config Persistence & Diagnostics (`paths.rs`, `config.rs`, `diagnostics.rs`, `ui/diagnostics_view.rs`)
- **`AppPaths::default_data_root()` (`paths.rs:13-22`)**: Uses `dirs::data_local_dir().join("Sonic4Recomp")` -> `%LOCALAPPDATA%\Sonic4Recomp` on Windows, `~/.local/share/Sonic4Recomp` (or `$XDG_DATA_HOME/Sonic4Recomp`) on Linux. Clean and XDG-compliant.
- **Dead Config Fields (`config.rs`)**:
  - `LauncherConfig.window` (`WindowPrefs { width, height }`, `config.rs:536-549, 589`) is serialized to TOML, **never applied to the viewport on startup (`main.rs:28`) and never updated on window resize**.
  - `LauncherConfig.per_game` (`BTreeMap<String, PerGameConfig>`, `config.rs:551-565, 593`) is serialized to TOML, **never read or modified anywhere in the codebase**.
  - `LauncherConfig::export_profile` / `import_profile` (`config.rs:806-839`) are **dead methods** with no UI buttons calling them.
- **Filesystem / VFS Symlink Workaround (`runtime.rs:199-219`)**:
  - Before `d02d7fa`, Windows `cellFs.c` mapped `/dev_hdd0/` to relative `"gamedata/dev_hdd0/"`. `runtime.rs:204-218` worked around this on Unix by symlinking `state/gamedata/dev_hdd0/game -> ../../dev_hdd0/game`, while on `#[cfg(not(unix))]` (Windows!) it did `fs::create_dir_all(&gamedata_game)` (creating an **empty** directory!). `d02d7fa` fixed Windows & Android `cellFs.c:83` to check `getenv("PS3_HDD0_ROOT")` first (matching Linux `cellFs.c:83`), which resolved that divergence.
- **Diagnostics & Logs (`diagnostics.rs`, `ui/diagnostics_view.rs`, `runtime.rs:614-644`)**:
  - `export_diagnostic_bundle` (`diagnostics.rs:15-82`) properly excludes `.rap`, `.edat`, and `keys_file` (note: `add_text_file_if_safe` checks `rap`/`edat` extensions; `config.keys_file` path is intentionally omitted from `diagnostic_summary.json`, and `linux_overlay` is also omitted from `diagnostic_summary.json`).
  - **Missing `stderr.log` Viewer (`ui/diagnostics_view.rs:137-172`)**: The UI only has a tab for `"Stdout do Jogo"` (`sess.stdout_log`), **not `sess.stderr_log`**, even though almost all Linux & Windows RSX/Vulkan/OpenGL/boot/EDAT/frame-cost logs go to `stderr.log`!
  - **Linux `AUDIO_KEY` Buffering Bug (`runtime.rs:290, 616-644` + `runtime/linux/ps3-native/src/launcher.cpp`)**: Windows `main.cpp:624` calls `setvbuf(stdout, NULL, _IONBF, 0)`, so `printf("[cellAudio] SetNotifyEventQueue(key=0x%llX)\n")` flushes immediately to `stdout.log`. Linux `launcher.cpp` **never calls `setvbuf(stdout, ...)`** and `cellAudio.c:1191` does not `fflush(stdout)`. When `stdout` is redirected to `stdout.log` with `PS3_VERBOSE=0`, glibc block-buffers `stdout` (4 KiB), so `SetNotifyEventQueue` may not flush to disk within the 30-second polling window, leaving the Home badge stuck on `"Verificando áudio/dados..."` (`AudioKeyVerdict::Pending`).

### 2.6 Auto-Updater (`launcher/src/updater/*` & `ui/updates.rs`)
1. **Hardcoded Windows Asset & Binary Names on Linux**:
   - `updater/github.rs:18-20, 309`: Only looks for `Sonic4RecompLauncher_Windows_x64_v{version}.zip`.
   - `updater/archive.rs:12-13, 91-100, 199-236`: Hardcodes `Sonic4RecompLauncher.exe`, `Runtime/ps3-native-module.exe`, and only allows `Runtime/*.dll`.
   - `updater/mod.rs:344, 608, 703`: Error strings say `"ZIP Windows"`, copies current Linux executable to `helper/Sonic4RecompUpdater.exe`, and spawns it.
   - `updater/install.rs:308-311, 344-346`: On Linux, `wait_for_pid` is a **no-op** (`// Linux: no equivalent wait-by-pid; the helper just proceeds`), installs `.exe` files into the Linux directory, and tries to relaunch `install/Sonic4RecompLauncher.exe`!
2. **Linux HTTP Security & Error-Classification Bugs (`updater/http.rs:437-557`)**:
   - **Unit Test Failure & SSRF/Host-Check Ordering**: `winhttp_exchange` (`line 212`) validates `parse_https(url)?` **before** opening a connection. `ureq_exchange` (`line 437`) **skips `parse_https(url)?` before `req.call()`**, connecting to arbitrary URLs/hosts first and only checking `final_host_ok` if a 2xx response succeeds! Consequently, `updater::http::tests::cancelled_download_removes_partial_file` (`line 647`, `download_file("https://evil.example/Sonic4.zip", ...)`) **fails on Linux** (returns DNS/connection `Offline`/`Unavailable` instead of `NetError::UnsafeUrl`).
   - **Broken HTTP 403/429 Rate-Limit Detection on Linux**: `ureq 2.9` returns `Err(ureq::Error::Status(code, response))` for all HTTP 4xx/5xx responses. `ureq_exchange` (`lines 457-468`) maps **every** `Err(e)` to `NetError::Unavailable { status: None, detail: e.to_string() }` without matching `ureq::Error::Status(code, resp)` or calling `classify_status()`, so GitHub HTTP 403 / 429 rate limits are never recognized as `NetError::RateLimited` on Linux.
3. **`open_url_in_browser` (`updater/mod.rs:885-890`)**: On Linux, ignores `.spawn()` result and unconditionally returns `true` even if `xdg-open` fails to spawn.

### 2.7 Runtime Discovery, SHA Verification & Process Management (`paths.rs`, `catalog.rs`, `runtime.rs`)
- **Binary Discovery (`paths.rs:138-167`)**:
  - Windows searches `Runtime/ps3-native-module.exe` and `runtime/ps3-native-module.exe`, then `$SONIC4_RUNTIME_EXE`.
  - Linux searches `Runtime/ps3-native` and `runtime/ps3-native`, then `$SONIC4_RUNTIME_EXE`.
- **Promoted Runtime SHA (`catalog.rs:58-61`)**: Embedded at compile time from `option_env!("SONIC4_RUNTIME_SHA256")` (empty `""` in dev builds -> `build_identity = "custom-<12hex>"`).
- **CLI Args & Working Directory (`runtime.rs:286-291`)**: Invokes `<Prepared/runtime/ps3-native[-module.exe]> <Prepared/self/EU_Retail.ELF>` with `current_dir = <Prepared/state>`. Matches `runtime/linux/ps3-native/src/launcher.cpp:421` (`argv[1]` = PPU ELF) and Windows `templates/project/main.cpp`.
- **Single-Instance Check & Stop (`runtime.rs:80-89, 703-733, 910-940`)**:
  - On Linux, `is_runtime_process_already_running()` scans `/proc/<pid>/exe` symlinks for `file_name() == "ps3-native"`. (Solid for same-UID processes.)
  - On Linux, `send_wm_close_to_pid(pid)` spawns external `Command::new("kill").args(["-TERM", ...])` without `.wait()` (`libc::kill(pid as i32, libc::SIGTERM)` is already available since `libc = "0.2"` is a direct dependency in `Cargo.toml`!), sleeps 500 ms, then `ch.kill()` (`SIGKILL`).

---

## Part 3: Exhaustive Cross-Check of All 62 Env Vars in `launcher/src/runtime.rs` vs Linux & Windows Runtimes

Every `.env(...)` and `.env_remove(...)` call in `launcher/src/runtime.rs:301-572` cross-checked against `getenv` / `_wgetenv` / `ps3_env_once` in `runtime/linux/ps3-native/` and `runtime/windows/ps3-native/`:

### A. Env Vars Read by **BOTH** Windows and Linux Runtimes (38 vars)
| Env Var | `runtime.rs` Line | Linux Runtime Consumer | Windows Runtime Consumer | Notes |
|---|---|---|---|---|
| `PS3_VERBOSE` | 315 | `ps3_log.h:41` | `ps3_log.h:41` | `"0"` quiets per-wait log spam |
| `PS3_VFS_ROOT` | 316 | `launcher.cpp:211`, `cellFs.c:89`, `sys_fs.c:228` | `module_hooks.cpp:728`, `cellFs.c:89`, `sys_fs.c:228` | `/dev_bdvd` root |
| `PS3_HDD0_ROOT` | 317 | `cellFs.c:83`, `cellGame.c:72`, `sceNp.c:429`, `sys_fs.c:237`, `ppu_fs.cpp:170` | `native_storage.cpp:43`, `cellFs.c:83`, `cellGame.c:80`, `sys_fs.c:237`, `ppu_fs.cpp:201` | Fixed on Win/Android in `d02d7fa` |
| `PS3_HDD1_ROOT` | 318 | `cellSysutil.c:597`, `sys_fs.c:250`, `ppu_fs.cpp:184` | `cellSysutil.c:688`, `sys_fs.c:250`, `ppu_fs.cpp:202` | `/dev_hdd1` cache partition |
| `PS3_GAMEDATA_ROOT` | 321 | `cellSaveData.c:65`, `sceNpTrophy.c:55` | `cellSaveData.c:65`, `sceNpTrophy.c:55` | Saves & trophies root |
| `PS3_TITLE` | 323 | `launcher.cpp:254` | `templates/project/main.cpp:280` | Window title |
| `PS3_PRIO_START` | 325 | `sys_ppu_thread.c:132` | `sys_ppu_thread.c:142` | SurMixer race fix |
| `PS3_FRAMELOG` | 326 | `launcher.cpp:332` | `templates/project/main.cpp:401` | Frame-timing CSV |
| `PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILES` | 328 | `rsx_opengl_backend.c:1752` **(GL only!)** | `cellGcmSys.c:419`, `rsx_vulkan_backend.c:4025`, `rsx_opengl_backend.c:1635` | **Missing in Linux Vulkan & `cellGcmSys.c`!** |
| `PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE10` | 329 | `rsx_opengl_backend.c:1753` **(GL only!)** | `cellGcmSys.c:420`, `rsx_vulkan_backend.c:4026`, `rsx_opengl_backend.c:1636` | **Missing in Linux Vulkan & `cellGcmSys.c`!** |
| `PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE9` | 330 | `rsx_opengl_backend.c:1754` **(GL only!)** | `cellGcmSys.c:421`, `rsx_vulkan_backend.c:4027`, `rsx_opengl_backend.c:1637` | **Missing in Linux Vulkan & `cellGcmSys.c`!** |
| `PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE5` | 331 | `rsx_opengl_backend.c:1755` **(GL only!)** | `cellGcmSys.c:422`, `rsx_vulkan_backend.c:4028`, `rsx_opengl_backend.c:1638` | **Missing in Linux Vulkan & `cellGcmSys.c`!** |
| `PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE7` | 332 | `rsx_opengl_backend.c:1756` **(GL only!)** | `cellGcmSys.c:423`, `rsx_vulkan_backend.c:4029`, `rsx_opengl_backend.c:1639` | **Missing in Linux Vulkan & `cellGcmSys.c`!** |
| `PS3RECOMP_ENG_FEEDBACK_PER_PASS` | 337 | `rsx_draw_engine.c:2985` | `rsx_draw_engine.c:3334` | Active on both |
| `PS3RECOMP_GCM_PPU_PUT_KICK` | 340 | `cellGcmSys.c:2124` | `cellGcmSys.c:2342` | Active on both |
| `PS3RECOMP_GRAPHICS_BACKEND` | 343 | `launcher.cpp:101` | `templates/project/main.cpp:168` | `vulkan` / `opengl` |
| `PS3RECOMP_VK_WINDOW` | 344 | `rsx_vulkan_backend.c:1942` | `rsx_vulkan_backend.c:2024` | Active on both |
| `PS3RECOMP_VK_WIDTH` | 345 | `launcher.cpp:263` | `templates/project/main.cpp:289` | Active on both |
| `PS3RECOMP_VK_HEIGHT` | 346 | `launcher.cpp:265`, `cellVideoOut.c:43` | `templates/project/main.cpp:296` | Active on both |
| `PS3RECOMP_GL_WINDOW` | 356 | `rsx_opengl_backend.c:480` | `rsx_opengl_backend.c:453` | Active on both |
| `PS3RECOMP_GL_WIDTH` | 357 | `launcher.cpp:263` | `templates/project/main.cpp:286`, `rsx_opengl_backend.c:2579` | Active on both |
| `PS3RECOMP_GL_HEIGHT` | 358 | `launcher.cpp:265`, `cellVideoOut.c:44` | `templates/project/main.cpp:293`, `rsx_opengl_backend.c:2580` | Active on both |
| `PS3RECOMP_GL_GUEST_PROGRAMS` | 360 | `rsx_opengl_backend.c:496` | `rsx_opengl_backend.c:469` | Active on both |
| `PS3RECOMP_GL_ANISO` | 368 | `rsx_opengl_backend.c:820` | `rsx_opengl_backend.c:716` | Active on both |
| `PS3RECOMP_GL_FPS` | 376 | `rsx_opengl_backend.c:2723` | `rsx_opengl_backend.c:2584` | Active on both |
| `PS3RECOMP_ASPECT_RATIO` | 379 | `rsx_opengl_backend.c:897` | `rsx_opengl_backend.c:793` | **OpenGL only** on both OSes |
| `PS3RECOMP_VK_OUTPUT_FILTER` | 381 | `rsx_opengl_backend.c:895` | `rsx_opengl_backend.c:791` | **OpenGL only** on both OSes (despite `VK_` prefix!) |
| `PS3RECOMP_VK_GUEST_PROGRAMS` | 385 | `rsx_vulkan_backend.c:1252` | `rsx_vulkan_backend.c:1395` | Active on both |
| `PS3RECOMP_VK_DIRECT_PRESENT` | 393 | `rsx_vulkan_backend.c:2318` | `rsx_vulkan_backend.c:2626` | Active on both |
| `PS3RECOMP_VK_FPS` | 397 | `launcher.cpp:350`, `rsx_vulkan_backend.c:4748` | `main.cpp:414`, `rsx_vulkan_backend.c:6240` | Active on both |
| `PS3RECOMP_OVERLAY` | 400 | `perf_overlay.c:69` | `perf_overlay.c:66` | Hardcoded `"0"` by launcher (no UI toggle) |
| `RSX_VK_PRESENT_MODE` | 401 | `rsx_vulkan_backend.c:2060`, `rsx_opengl_backend.c:619` | `rsx_vulkan_backend.c:2203`, `rsx_opengl_backend.c:639` | Active on both (VK + GL) |
| `VK_DRAW_BATCH` | 407 | `rsx_vulkan_backend.c:4378` | `rsx_vulkan_backend.c:5422` | Active on both |
| `PS3RECOMP_VK_ANISO` | 420 | `rsx_vulkan_backend.c:4836` | `rsx_vulkan_backend.c:6338` | Active on both |
| `PS3RECOMP_VK_MSAA` | 426 | `rsx_vulkan_backend.c:4854` **(log-only stub!)** | `rsx_vulkan_backend.c:6364` (real MSAA) | Linux VK logs 1-sample warning only |
| `PS3RECOMP_GL_MSAA` | 427 | `rsx_opengl_backend.c:856` | `rsx_opengl_backend.c:752` | Real MSAA on both OSes |
| `PS3RECOMP_VK_SHADER_QUALITY` | 430 | `rsx_vulkan_backend.c:4818`, `rsx_opengl_backend.c:883` | `rsx_shader_spirv.cpp:70`, `rsx_vulkan_backend.c:6313`, `rsx_opengl_backend.c:779` | Active on both |
| `PS3RECOMP_FULLSCREEN` / `PS3RECOMP_VK_FULLSCREEN` | 518-522 | `rsx_vulkan_backend.c:1951`, `rsx_opengl_backend.c:606` | `rsx_vulkan_backend.c:2053`, `rsx_opengl_backend.c:729` | Active on both |
| `PS3RECOMP_VK_DEVICE` | 531 | `rsx_vulkan_backend.c:423` | `rsx_vulkan_backend.c:435` | Active on both |
| `PS3_NO_AUDIO` / `PS3_MUTE` / `PS3_AUDIO_BUF_MS` | 545-551 | `cellAudio.c:877, 216, 302` | `cellAudio.c:1051, 458, 339` | Active on both |
| `PAD_NO_KEYBOARD` | 549 | `cellPad.c:307` | `cellPad.c:318` | Active on both |

### B. Env Vars Read **ONLY on Windows** — **SILENTLY IGNORED by `runtime/linux/ps3-native`!** (20 vars)
| Env Var | `runtime.rs` Line | UI Setting / Purpose | Windows Runtime Location | Linux Runtime Impact |
|---|---|---|---|---|
| `RSX_VK_SYNC` | 403 | **"Sincronização Estrita de GPU"** checkbox & `Ultra` preset | `rsx_vulkan_backend.c:5568` | **DEAD UI SETTING ON LINUX** |
| `VK_DRAW_BATCH_FULL_BARRIER` | 411 | **"Barreira Completa entre Batches"** checkbox & `Ultra` preset | `rsx_vulkan_backend.c:5883` | **DEAD UI SETTING ON LINUX** |
| `PS3RECOMP_VK_PIPELINE_CACHE` | 526 | **"Cache de Pipeline Vulkan em Disco"** checkbox + **"Limpar Cache"** button | `rsx_vulkan_backend.c:6081` | **DEAD UI SETTING + DEAD CLEAR BUTTON ON LINUX** |
| `PS3RECOMP_VK_SHADER_MODE` | 428 | **"Shader Mode"** dropdown (`Async` vs `Sync`) | `rsx_vulkan_backend.c:6415` | **DEAD UI SETTING ON LINUX** |
| `PS3RECOMP_RSX_WCB` | 434 | **"Write Color Buffers (WCB)"** checkbox | `rsx_draw_engine.c:4903` | **DEAD UI SETTING ON LINUX** |
| `PS3RECOMP_RSX_WDB` | 445 | **"Write Depth Buffer (WDB)"** checkbox | `rsx_draw_engine.c:4905` | **DEAD UI SETTING ON LINUX** |
| `PS3RECOMP_RSX_RCB` | 456 | **"Read Color Buffers (RCB)"** checkbox | `rsx_draw_engine.c:4904` | **DEAD UI SETTING ON LINUX** |
| `PS3RECOMP_RSX_RDB` | 467 | **"Read Depth Buffer (RDB)"** checkbox | `rsx_draw_engine.c:4906` | **DEAD UI SETTING ON LINUX** |
| `PS3RECOMP_RSX_STRICT` | 471 | **"Strict Rendering Mode"** checkbox | `rsx_draw_engine.c:3318`, `rsx_vulkan_backend.c:6325` | **DEAD UI SETTING ON LINUX** |
| `PS3RECOMP_RSX_MT` | 482 | **"Multithreaded RSX"** checkbox | `rsx_present_thread.h:78` | **DEAD UI SETTING ON LINUX** |
| `PS3_FRAME_WAIT` | 304, 537 | **"Frame Wait extra (ms)"** slider (`0..=33 ms`) | `templates/project/main.cpp:320` (**ONLY checks `"coarse"`!**) | **DEAD SLIDER ON BOTH WINDOWS & LINUX** |
| `PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1` | 541 | **"Downmixer Experimental"** checkbox | `cellAvconfExt.c:255` | **DEAD UI SETTING ON LINUX** |
| `PS3_ENTER_BUTTON` | 547 | **"Botão de Confirmação"** dropdown (`Cross` / `Circle`) | `cellSysutil.c:481` | **DEAD UI SETTING ON LINUX** (hardcoded `CROSS` at `cellSysutil.c:430`) |
| `PS3RECOMP_KEYS_FILE` | 305, 310 | Optional runtime keys file for EDAT/SDAT | `ps3_user_keys.h:31` (**Required on Windows if `key.edat.dec` not cached!**) | Ignored on Linux (`EDAT_KEY_0/1` hardcoded in Linux `edat.c:306`) |
| `PS3_FLASH2_ROOT` / `PS3_FLASH3_ROOT` | 319-320 | `/dev_flash2`, `/dev_flash3` roots | `src/native_storage.cpp:348` | Ignored on Linux (`native_storage.cpp` on Linux doesn't map them) |
| `PS3_NATIVE_CONTENT_ID` | 322 | Title ID (`NPEB00153`) | `src/native_storage.cpp:142` | Ignored on Linux |
| `PS3RECOMP_AUDIO_EXPERIMENTAL_SUPPRESS_NOTIFY` | 333 | Internal audio flag (`"0"`) | `cellAudio.c:758` | Ignored on Linux |
| `PS3RECOMP_NATIVE_STOP_HOLD_MS` | 334 | Hold on native stop (`"600000"`) | `src/native_stop.cpp:48` | Ignored on Linux |
| `PS3RECOMP_ENG_VCACHE` / `PS3RECOMP_ENG_VCACHE_STATS` | 335-336 | Vertex cache flags (`"0"`) | `rsx_draw_engine.c:4875, 4879` | Ignored on Linux |
| `PAD_RECORD` / `PAD_REPLAY` | 302-303 | `env_remove` safety | `cellPad.c:981, 1167` | Ignored on Linux |

### C. Env Vars Read **ONLY on Linux** — **SILENTLY IGNORED by `runtime/windows/ps3-native`!** (1 + 3 MangoHud vars)
| Env Var | `runtime.rs` Line | UI Setting / Purpose | Linux Runtime Location | Windows Runtime Impact |
|---|---|---|---|---|
| `PS3_VIDEO_RES` | 348 | **"Resolução PS3 (Video Out)"** dropdown (`Auto` / `1080p` / `720p`) | `cellVideoOut.c:37` (works for **both** VK & GL on Linux, yet UI disables it on GL!) | **DEAD UI SETTING ON WINDOWS** (`runtime/windows/.../cellVideoOut.c` hardcodes 720p and never reads `PS3_VIDEO_RES`!) |
| `MANGOHUD` / `LD_PRELOAD` / `MANGOHUD_CONFIGFILE` | 560-563 | **"MangoHud"** card (`#[cfg(target_os = "linux")]`) | Consumed by `ld.so` + `libMangoHud.so` / Vulkan layer | Correctly Linux-only in UI & `runtime.rs` |