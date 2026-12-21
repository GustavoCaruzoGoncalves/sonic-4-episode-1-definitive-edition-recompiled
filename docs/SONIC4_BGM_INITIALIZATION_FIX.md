# Sonic 4 — BGM initialization vs New Game / ZONE11

Updated 2026-12-18. Investigation in progress. Filesystem `/dev_hdd0` fix **preserved**. AOT **not** regenerated (instrumentation patched into existing `ppu_recomp_boot_a0004.cpp` only).

## Confirmed dependency: BGM blocks stage load

After New Game (CROSS), the menu state machine parks in `func_001195B4` (callback at `+0x228`).

Gate logic (AOT):

1. `func_0011A7FC` reads readiness at `**(TOC-0x35C0)`. Word0 != 0 means the load task is still alive and the function returns 0. Word0 == 0 falls through to word `+4`. With both words 0 it returns ready. Measured at the arm: `w0=0 w4=0`, so this gate is open. The earlier note that `w0==0` causes the early exit is wrong.
2. Alternate path (bit12 of `+0x248` set): `func_00107728` returns ready only when `**(TOC-0x3B9C) == 0` (busy slot cleared).
3. Only then does `func_001195B4` OR bit0 into `+0x248` and clear `+0x228`.
4. Without bit0, `func_0011A2E4` never reaches the mode that dispatches `func_000B0038` → `func_000C5CE0` → stage table walker `func_00052640` → **`G_ZONE1/MAP/ZONE11_MAP.AMB`**.

Logged while stuck: `w0=0 w4=0 busy=0x11069908 f248=…` — busy holds the live `DM_SND_BGM_PLAYER_MAIN` object EA.

**Conclusion:** New Game waits on BGM player completion. Forcing `busy=0` without fixing CRI ready would be a fake advance; the real unlock is the voice-ready → `[bgm] complete` / `[bgm] ack` chain.

## BGM player state machine

Instrumented symbols in AOT (`[bgm]` / `[bgm-ts]`):

| Event | Function | Role |
|---|---|---|
| tick | `func_00107BC8` | Polls control word at `*(TOC-0x3BA0)`. LSB=1 → `[bgm] complete`. Else runs step OPD. |
| request | `func_001076FC` | ORs `0x4` into control word (issued e.g. from `func_0011912C`, lr=`0x00119240`, after New Game). |
| step | various (`0010787C`…`00107B18`) | Advances player FSM. |
| wait | `func_00107B18` | Calls `func_00107C80` then `func_001081D0`; **non-zero = keep waiting**. |
| complete | end of tick | Calls `func_00010764`, clears control word. |
| ack | `func_00107750` | Clears caller flag; ORs bit0 into control companion. |
| clear busy | `func_00107740` | Writes 0 to `*(TOC-0x3B9C)`. |

### Post-request stall (Linux retail) — measured 2026-12-18

Vision pad + timestamp instrumentation (`/tmp/sonic4-bgmts-035524/`):

1. Title/menu: `[bgm] tick` / steps through `0010787C` … `00107A9C`.
2. Enters step `00107B18` and polls CRI voice pair at `TOC-0x3B68`.
3. **Frozen status (32 samples, never changed):**
   - `voice0 status=0x00000003` (ptr block `0x003C6470`)
   - `voice1 status=0x80000001`
4. Later `[bgm-ts] request lr=00118FF4` (New Game path) while still inside that wait.
5. `[arm] busy=0x11069908` persists; **no** `[bgm] complete` / `[bgm] ack`; `audio-peak=0`; no `ZONE11`.

Decode of the wait predicates (AOT):

- `func_00107C80`: if status LSB==0 → return 1; else return **bit1** of status.
- `func_001081D0`: same for voice1.
- `func_00107B18`: advances only when `07C80≠0` **and** `081D0≠0`.
- With `voice0=0x3` → bit1=1 (passes). With `voice1=0x80000001` → bit1=**0** → `081D0` returns 0 → **early return, no FSM advance**.

So the hard stop is **voice1 stuck at `0x80000001`** (high bit set; bit1 clear). That matches “CriSr/voice started flag without becoming ready,” not a missing `data.cpk` path. Windows `cri_music/fix2` shows SPU GETs of tens of MiB from music MBs and `peak` up to ~0.48 — Linux never leaves this status pair.

## `SOUND/SONICDL_SNG01.CPK` (host content OK)

Parsed from Prepared `data.cpk` (tools: `criutf.py` / experiment `cpk_probe.py`):

| Item | Value |
|---|---|
| Outer path | `SOUND/SONICDL_SNG01.CPK` @ abs `0x477800` |
| FileSize / ExtractSize | 100 138 368 (uncompressed nested CPK) |
| Nested magic | `CPK ` + LE UTF size; TOC @ +2048 |
| Nested files | 42 tracks (AAX) |
| First stage theme | `S4EP1_00_Z1A1_Normal_Mixed4816_wav.aax` @ `0x478b88`, 2 214 680 bytes |
| AAX table | `@UTF` name `AAX`, 2 rows (`data`, `lpflg`) |
| Partitions | ADX enc=3, block=18, 4-bit, **2 ch**, **48000 Hz**, ver=4; copyright `(c)CRI` |

Companion: `SOUND/SONICDL_SNG01.CSB` (3464, CRILAYLA) + `SOUND/SND_FX.CSB` (@UTF). Content layout matches Windows experiment offsets (`ppu_fs.cpp` comments).

Boot/title already reads nested CPK header/TOC (`CPK`/`TOC` magics in `[fs] read`). Stage BGM needs the **voice-ready** path after `[bgm] request`, not merely TOC presence.

## Audio ↔ phase

| Platform | Evidence |
|---|---|
| Linux (current) | `AUDIO_KEY=OK`, rifkey present, no BUY_SCREEN; peak=0; busy stuck; no ZONE11 |
| Windows cri_music `fix2` | `audio-peak` up to ~0.48 (ADX path produces samples on that build) |
| Android | Splash Hill gameplay photo — stage+audio existed on that stack |

Linux `cellAudio` already BE-swaps guest float32 (`ld_be_f32`). Near-zero samples at the port mean **CriSr/SurMixer feed silence**, not a host endian mix bug alone. CriSr SPU image `527368146` **does** start lifted on Linux; Spurs `.c` matches Windows after parity. Remaining gap: **voice status bits at TOC-0x3B68 never assert**, so BGM FSM never completes → stage arm never runs.

## Filesystem note (do not regress)

`cellFs` now maps `/dev_hdd0/` → `$PS3_HDD0_ROOT` (was empty `gamedata/dev_hdd0/`). Symlink `state/gamedata/dev_hdd0/game` → real HDD game tree kept as belt-and-suspenders. This investigation assumes that fix stays.

## Instrumentation added

In `build/linux-aot/ppu-gen/boot/ppu_recomp_boot_a0004.cpp` (backup under `/tmp/ppu_recomp_boot_a0004.cpp.bak-bgm-*`):

- `[bgm-ts]` timestamps on request / ack / complete / arm
- Voice status polls: `voice0` / `voice1` status words from `func_00107C80` / `func_001081D0`

Runtime SHA after instrumented link: see session log / `sha256sum build/linux-runtime-aot/ps3-native`.

## Success criteria (not yet met)

1. `AUDIO_KEY=OK`
2. BGM initializes (voice status LSB set; samples on port)
3. `DM_SND_BGM_PLAYER_MAIN` busy clears
4. New Game continues
5. `ZONE11_MAP.AMB` requested
6. First stage visible
7. Audible audio

## Root cause (measured 2026-12-18)

Evidence: `/tmp/sonic4-voice1q-040436/`, `/tmp/sonic4-voice1opd-040722/`.

### Causal chain

1. BGM step `00107A9C` → `func_00107D60` starts **voice1** (`vh=0x003C6038`) with cue **`snd_sng_title`** (`0x00297718`).
2. `func_000E795C` attaches; pending OR sets status → `0x80000003` (high bit + bit0 + bit1 still set).
3. Mixer tick `func_000E7FEC` polls Cri backend via `func_001AF348`, which returns `*(obj+0x778)` for `obj=0x137C4700`.
4. Ready rule in `000E7FEC`: bit1 stays set only when `code ∈ {0,3,4}` (`(1<<code) & 0x19`). Otherwise **clears bit1**.
5. Immediately after attach, `code` becomes **1** and never leaves it → status frozen at **`0x80000001`**.
6. `func_00107B18` / `func_001081D0` see bit1 clear → BGM FSM never completes → busy stays → New Game never arms → **no `ZONE11_MAP.AMB`**.

### Meaning of `code=1`

`func_001AF64C` derives `+0x778` from counters:

| Condition | code |
|---|---|
| `*(obj+0x7A8) > 0` | 4 |
| `*(obj+0x7A0) > 0` | **1 (loading)** |
| `*(obj+0x7A4) > 0` | 2 |
| else / `+0x790` | 0 or 3 |

So **loading flag `*(0x137C4700+0x7A0)` stays > 0**. Transitions go through `func_001AF7D0(obj, from, to)` (inc/dec of those counters).

Measured (`/tmp/sonic4-critrans-040905/`): **exactly one** transition on the title object:

```
cri-trans obj=137C4700 from=0 to=1 7A0=0 778=0 lr=001B648C
```

Enter-loading (`0→1`) runs at attach; **no** later `from=1 → …` ever appears, so `+0x7A0` never returns to 0 and `code` stays 1.

### Contrast

| | Linux (stuck) | Windows cri_music fix2 |
|---|---|---|
| After title attach | `cri-query code=1` forever | ADX SPU GETs (MB `0x133`/`0x138`) + `peak` up to ~0.48 |
| `spu-gethist` | none observed in retail Linux run | heavy |
| Nested `SNG01` TOC | read (`CPK`/`TOC` magics) | read + streamed |

Host `SOUND/SONICDL_SNG01.CPK` content and filesystem fix are **not** the remaining bug; CriSr/CriAu **fails to finish loading** `snd_sng_title` after attach.

### Leave-loading path that never runs

| Step | Function | Role |
|---|---|---|
| Start load | `func_001B6450` → `001D5928` → `001AF7D0(…, from=0, to=1)` | Sets wrapper `+0x20=1`, bumps `obj+0x7A0` |
| Finish load | `func_001B64A4` → `001AF7D0(…, to=3)` | Should clear loading and set `code=3` |
| Who calls finish | `func_001BA030` / `001BA1F8` after `func_001B5CD8` returns ready | Gate on stream node |

`001B5CD8` → `001B5C48` requires `*(node+0x24) == expected` (unless expected is `-1`). That word is what the async ADX/CriSr completion must publish. On Linux it never matches, so `001B64A4` is never entered (no `from=1` transition).

### Fix target (do not fake busy/bit1)

1. Identify the stream node and who writes `node+0x24` (PPU `001CE630` / CriSr ProcessServer / SPU PUT).
2. Diff that completion vs Windows (where SPU GET histogram shows ADX MBs while `peak>0`).
3. Restore the completion so `001B5CD8` succeeds → `001B64A4` → `cri-trans from=1 to=3` → `code∈{0,3}` → bit1 sticks.
4. Confirm full chain: `[bgm] complete`/`ack` → busy clear → `ZONE11_MAP.AMB` → stage + `peak>0`.

Filesystem / AutoLoad2 fixes remain preserved. AOT not regenerated; instrumentation in `a0003`/`a0004`/`a0006`.
