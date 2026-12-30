# Drop Dash

Modelled on Sonic Mania: the button is held in the air, the jump ball starts to turn faster and faster, and on landing Sonic rolls away. The timing and the way it reads on screen were taken from reading a public decompilation of Sonic Mania; no code or asset of it is used.

The player is a state machine: sequence at `P+0x166C`, action at `P+0x1664`, ground flag `P+0x38` bit 0. The hooks are in `runtime/common/abilities/guest_hooks.cpp`.

## When it can start

A new press in the air arms the move. Charging starts when:

- the ability is on, and the player is Sonic or Super Sonic on foot, in control;
- he is off the ground, in a sequence from which the game itself allows the homing attack (jump, fall, spring, homing bounce, and the throws of Casino Street: flippers, bumpers, pinball slopes);
- the homing attack is not pressed on the same step.

A button held since before the jump or before running off a ledge does nothing. With the Drop Dash on Cross, one long press is therefore still an ordinary jump.

## Charge and release

| Steps held (59.94 Hz) | What happens |
|---|---|
| 1 to 19 | the ordinary jump ball |
| 20 | charge sound; the game's rolling ball with its glowing shell |
| 20 to 50 | the ball turns faster, animation rate 2.5 to 5.5 |
| after 50 | stays at 5.5 |

A change of sequence, such as a spring, clears the attack bit of the ball (`P+0x15F8`, bit 2). It is set again on every charging step, so the ball is never harmless while it charges.

With the Drop Dash on the jump button, that button never starts a homing attack in any of these sequences. The press that leaves a pinball slope is the game's own jump and does not charge. A press on the step of a landing becomes a jump.

Letting go, the homing attack, damage or losing control cancels the charge, and the jump ball comes back.

On the first contact with the ground, with the charge ready:

1. the game's landing (`func_000982CC`) turns the fall and the slope into ground speed;
2. `ability::drop_dash_speed` adds the impulse;
3. the game's roll (sequence 10) takes over, with the Spin Dash's release sound, dust, trail, camera delay and rumble.

| | Impulse | Cap |
|---|---|---|
| Sonic | 8.0 px/step (`0x8000`) | 12.0 (`0xC000`) |
| Super Sonic | 12.0 (`0xC000`) | 13.0 (`0xD000`) |

A quarter of the landing speed is added when he was already going that way. On a slope, half of a backward speed is taken off. The result is never under half the impulse, and never slows him down if he was faster. For comparison, the game runs at 9.0 (Super 15.0) and a full Spin Dash leaves at 13.0 (Super 15.5).

## Differences from Sonic Mania

- 20 steps to charge, against 22.
- The jump ball becomes the game's rolling ball, whose shell is the glow Sonic 4 already draws when he rolls. The shield moves of Mania do not exist here.

## Files

- `ability_rules.h`: times, spin and impulse
- `guest_hooks.cpp`: `drop_dash_step`, `drop_dash_release`, `ball_effect_step`
- `tests/play_tests.py`: the played cases
