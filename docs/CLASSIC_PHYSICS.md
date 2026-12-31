# Classic physics

Off by default. *Settings > Gameplay > Physics* in the launcher, or the *Game* page of the menu inside the game, changes how Sonic gains speed,
rolls, jumps and falls. It is the same on Windows, Linux, Android and Nintendo Switch.

| Choice | `SONIC4_PHYSICS` | What it is |
|---|---|---|
| Sonic 4 | anything else | the original game, unchanged |
| Sonic Mania | `mania` | the rules and the numbers of Sonic Mania, to the last bit |
| Adapted | `adapted` | the rules of Sonic Mania with numbers for the levels of this game |

## What the player notices

| | Sonic 4 | Sonic Mania | Adapted |
|---|---|---|---|
| Running on level ground, at most | 9 px per step (Super Sonic 15) | 6 (Super Sonic 10, speed shoes 12) | 9 (Super Sonic 15, speed shoes 12) |
| Speed in the air | kept | about a third is lost near the top of a jump | kept |
| A jump held to the end | 93 px high | 106.6 px high | 106.6 px high |
| Rolling | slows down soon | gains speed downhill, up to 18 | as Mania |
| Standing still on a wall | possible: rolled up, or pushing against it | he falls or slides down, but a slow ball pushed uphill can stay | he falls or slides down |

With the physics of Mania he is slower on level ground and in long chains of jumps, and faster from slopes and from the ball. That is how Mania plays, not a fault: from
8.85 px per step, one jump on level ground ends at 5.7, and a Drop Dash on landing brings him back to 9.5. The levels here were drawn for the
faster running of this game. **Adapted** is for that: the same slopes, rolling and falls, but he runs at 9, and the same jump ends at 9.0.

About falling off a loop, measured on the loop of Splash Hill Act 3: upside down and slower than 2 px per step, he falls in all three. On the wall
of the loop it differs. In the original he stays at 87 degrees with no speed at all for as long as Down is held; with the other two he is off the
steep part in about half a second or less.

## The numbers

Pixels per step (60 steps per second); the rules count in 1/65536 pixel, and angles in 256 to the turn.

| | Top speed | Acceleration | Braking | Rolling friction | Jump | Jump cut to |
|---|---|---|---|---|---|---|
| Sonic | 6 | 0.046875 | 0.5 | 0.0234375 | 6.5 | 4 |
| Super Sonic | 10 | 0.1875 | 1 | 0.0234375 | 8 | 4 |
| Speed shoes | 12 | 0.09375 | 0.5 | 0.0234375 | 6.5 (Super 8) | 4 |
| Under water | half | half | half | half | 3.5 | 2 |

These are Mania's. Adapted changes only these:

| Adapted | Top speed | Friction without a direction | Jump under water | Spin dash |
|---|---|---|---|---|
| Sonic | 9 (6 under water) | 0.09375 | 4 | 9 to 13 |
| Super Sonic | 15 (10 under water) | 0.09375 | 4 | 11 to 15 |
| Speed shoes | 12 (8 under water; Super 15) | 0.09375 | 4 | 9 to 13 |

It also leaves out the loss of speed in the air, and a push against the ball stops it at most, so that it cannot be held still on a slope.

In the air he accelerates twice as fast as on the ground. Gravity is 0.21875 (0.0625 under water). While he rises slower than 4 px per step he
loses 1/32 of his horizontal speed on each step. A slope adds 0.125 × sine on foot, 0.3125 × sine rolling downhill and 0.078125 × sine uphill. The spin
dash of Mania leaves at 8 to 12 (Super 11 to 15).

## How it works

`runtime/common/classic_physics/` has the rules as pure functions on whole numbers (`classic_rules.h`) and their connection to the game
(`guest_hooks.cpp`). On each step the game decides what Sonic does, moves him and finds out what he touched. Where one of the game's own movers for
running, rolling, falling or jumping would run, the rule runs instead. Off, those hooks change nothing.

The rest stays the game's: the shape of the ground and what counts as touching it, the homing attack, damage, springs, boosters, bumpers, pinball,
the mine cart, scripted walks, and the camera. After a spring he steers as in Mania, but flies as high as the level needs.

## How it was checked

| Compared | Steps | Different |
|---|---|---|
| `reference.py` with the functions of Sonic Mania itself, random states (`check_sources.py`) | 1,000,000 | 0 |
| `classic_rules.h` with `reference.py`, random states (`test_reference.py`) | 200,000 | 0 |
| The real game with `reference.py` running free beside it (`play_physics.py`) | 30,397 | 0 |
| The same with Adapted, whose reference has its numbers | 30,812 | 0 |
| The option off with the game before this change, five acts, the whole state of the player | 10,633 | 0 |

Sources: the decompilations of Sonic Mania and of its engine, `Rubberduckycooly/Sonic-Mania-Decompilation` and `RSDKModding/RSDKv5-Decompilation`.
They were read, and compiled outside of the repository to check the reference; none of their code is here.

In the third row the reference gets the controls and what the ground did. It takes a speed from the game only where something that is not Mania's
gave one: a spring, the homing attack, a Drop Dash, a respawn.

The original game was read for the first row, so only the choice *Sonic Mania* can be called identical to it. Adapted is this project's own.

Can the levels be finished? Splash Hill Act 1 was got through from the start to the goal by a test player that only runs, jumps and looks for a way,
in stretches: it was put back at the furthest place it stood. The first part used the physics of Mania, the rest Adapted. The other acts were not
played to the end; in those where it was tried, the test player also got stuck with the original physics.

## Known differences from Sonic Mania, also with its own numbers

- **Ground, walls and ceilings** are found by this game's collision, with its own sensors. When he loses the ground, or bumps his head, is its decision.
- He does not land on steep ceilings, and his middle does not move down when he curls up.
- The side he runs on (floor, wall, ceiling) is worked out once per step; Mania may do it more than once at high speed.
- **Springs** and other parts of the levels throw him as high as in this game.
- Getting up from a crouch takes as long as this game's animation.
- **Drop Dash and Peel Out** keep their own launch speeds. The Drop Dash uses Mania's numbers, but never slows him down: Mania would bring a landing above
  12 back to 12.
- The Peel Out needs him to stand still. With these rules he may still be sliding down a slope where this game would have stopped him; the button then
  makes him jump.
- The homing attack does not exist in Mania and stays as it is.

## Results

A result in which any step used one of the two is not sent to the online rankings, also when the option was turned off or the act resumed from a
checkpoint before the goal. A new attempt starts clean. The records in the save of the player are not separated, and the game's own Rankings screen
sends those; so the runtime writes down the values that must stay out (`unranked_records.txt`, beside the saves) and does not send them.

Checked in the real game with a stand-in for the online client, to the results screen: the original is sent, the other two are not; after a death,
a new attempt with the original is sent, and one that goes on from a checkpoint is not. The real server was not used.

## Tests

`ctest` runs `test_classic_physics` and `test_reference.py`. The other two need what is not in the repository:

    python3 runtime/common/classic_physics/tests/play_physics.py --game <lab build> --prepared <folder> --keys <platform_runtime.ini> [--physics adapted]
    python3 runtime/common/classic_physics/tests/check_sources.py --mania <folder>
