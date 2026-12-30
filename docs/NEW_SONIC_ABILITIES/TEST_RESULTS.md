# Test results

All runs were on the PC, 28 December 2026. Switch and Android were not used. Saves were copies.

## Unit tests

- `ctest` in the lab build: the abilities in five modes (off, on Square, on the jump button, benchmark, wrong value) and the settings menu, 6 of 6 passed.
- Launcher, `cargo test`: 128 passed, 0 failed, 1 ignored. Four are about this page: what the variables say, the modes, the names shared with the runtime and the menu, and choices surviving a restart (older files get the defaults).

## Play tests, Linux

The game is built with `-DSONIC4_ABILITIES_LAB=ON`. `play_tests.py` starts it without a window, plays each case from a script and reads a trace of every simulation step.

```
python3 -B runtime/common/abilities/tests/play_tests.py \
    --game build/abilities-lab/ps3-native \
    --prepared <prepared game> --state <copy of a prepared state> \
    --keys <platform_runtime.ini> --out <folder> --jobs 5
```

Result on the final build, in a clean folder: **all passed**.

| Run | Cases |
|---|---|
| Casino Street, Sonic | Drop Dash: held until landing, to the left, let go in the air, already fast, too short, hurt while charging, homing attack takes over, held from before a fall, pressed during a fall, steep ramp. Peel Out: full, least, part of the charge, to the left, quarter pipe, too short, held for long, jump again, hurt while preparing. Jumping without looking up, or running with Up held, is still a jump. Homing attack where it was. Square does not turn him Super |
| Casino Street, Super Sonic | the same main cases; rings go on being spent |
| Drop Dash on Cross | pressed from two steps before a landing to two after, shot from a pinball slope, pressed again in the air, let go, one long press is only a jump, homing attack on Square (also while charging) and not on Cross, Peel Out |
| Springs | Drop Dash on both buttons through a spring, early and late in the charge |
| Mad Gear, slopes and walls | Peel Out up, down and into a wall; Drop Dash beside a wall and on the slope |
| Splash Hill, loop | both round the loop |
| Splash Hill, enemies | nothing while the act begins; Drop Dash rolls through an enemy; Peel Out into one hurts |
| Super Sonic music | special theme starts and the stage music returns; keep stage never silences it |
| Menu inside the game | off is off, on works at once, turned off while preparing or charging leaves nothing behind |
| Unused abilities | on but never used: 2400 steps identical to the same play with them off |

## Pictures

Recorded and looked at frame by frame: the Drop Dash to both sides and as Super Sonic, and the Peel Out from walk to run to figure eight. The launcher page was opened on a virtual screen in Portuguese, and the choices clicked were checked in the saved file.

## Sound

With an earlier build of the same music option, three equal plays were recorded and compared with one that never transforms. With Keep Stage Music the stage music stays in place through the transformation. With Special Theme it stops and returns at the same place. The music code has not changed since; the redesign was checked by the music flags in the play tests.

## Windows

The Windows runtime was cross-built with `scripts/build-windows-runtime.sh` and played under Wine on the same PC, with a recorded controller and no lab driver: Splash Hill Act 1, Peel Out and Drop Dash repeated one after the other. In the pictures Sonic runs on the spot and takes off, charges the ball in the air, and rolls away through enemies. The full list of cases above ran on Linux only, and nothing ran on a real Windows machine.

Under Wine the game needs an audio device: without one the screen stays black when an act loads. A build from before the abilities does the same.
