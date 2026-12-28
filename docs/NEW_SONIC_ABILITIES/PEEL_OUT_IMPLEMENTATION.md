# Peel Out

Modelled on Sonic CD: standing still, look up and press jump. Sonic runs on the spot while Up is held and takes off when it is released. The pace was taken from reading a public decompilation of Sonic CD; no code or asset of it is used.

## When it can start

Up held, no left or right, and a new press of the jump button, while Sonic stands still on the ground (standing or looking up), in control, with no gimmick holding him. That press is used up, so he does not jump. Jumping without looking up, or while running with Up held, is still a jump.

One sequence was added after the game's 71: number 71, the preparation. The sequence tables are copied to guest memory with room for it; the game's own entries are the same. While preparing, ground speed is zero, he falls if the floor goes, and pressing jump again changes nothing.

## Charge and launch

| Steps (59.94 Hz) | Feet | Letting go of Up |
|---|---|---|
| 1 to 15 | walking | he only stops |
| 16 to 26 | running | takes off, faster the longer he waited |
| 27 to 31 | figure eight | the same |
| 32 or more | figure eight | takes off at full speed |

It never takes off by itself.

| | Least | Full |
|---|---|---|
| Sonic | 6.0 px/step (`0x6000`) | 12.0 (`0xC000`) |
| Super Sonic | 9.0 (`0x9000`) | 15.0 (`0xF000`) |

At the launch he enters the game's own run (sequence 1) at that speed. For 40 steps the ground does not brake him, and the speed then fades as after a fast landing. Slopes, walls, loops, enemies and damage are those of the run: it is not an attack, so running into an enemy hurts.

The charge sound plays at the start and the release sound at the launch, with the dust, trail, camera delay and rumble of the Spin Dash.

## Super Sonic

The same command. Rings go on being spent while he prepares. The game does not draw the blur of the feet for Super Sonic, so there is none here either.

## Files

- `ability_rules.h`: times and speeds
- `guest_hooks.cpp`: `peel_out_step`, `peel_out_feet`, `peel_out_launch`, `install_tables`
- `tests/play_tests.py`: the played cases
