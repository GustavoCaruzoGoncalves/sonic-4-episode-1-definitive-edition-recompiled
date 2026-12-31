# Classic physics

Off by default. *Settings > Gameplay > Physics* in the launcher, or the *Game* page of the menu inside the game, changes how Sonic gains speed,
rolls, jumps and falls from the rules of this game to those of **Sonic Mania**. It is the same on Windows, Linux, Android and Nintendo Switch.

`SONIC4_PHYSICS=mania` turns it on for the runtime; anything else is the original game.

## What the player notices

| | This game | Classic physics |
|---|---|---|
| Running on level ground, at most | 9 px per step (Super Sonic 15) | 6 (Super Sonic 10, speed shoes 12) |
| Speed in the air | kept | about a third is lost near the top of a jump |
| A jump held to the end | 93 px high | 106.6 px high |
| Rolling | slows down soon | gains speed downhill, up to 18 |

So he is slower on level ground and in long chains of jumps, and faster from slopes and from the ball. That is how Mania plays, not a fault: from
8.85 px per step, one jump on level ground ends at 5.7, and a Drop Dash on landing brings him back to 9.5. The levels here were drawn for the
faster running of this game.

## The numbers

Pixels per step (60 steps per second); the rules count in 1/65536 pixel, and angles in 256 to the turn.

| | Top speed | Acceleration | Braking | Rolling friction | Jump | Jump cut to |
|---|---|---|---|---|---|---|
| Sonic | 6 | 0.046875 | 0.5 | 0.0234375 | 6.5 | 4 |
| Super Sonic | 10 | 0.1875 | 1 | 0.0234375 | 8 | 4 |
| Speed shoes | 12 | 0.09375 | 0.5 | 0.0234375 | 6.5 (Super 8) | 4 |
| Under water | half | half | half | half | 3.5 | 2 |

In the air he accelerates twice as fast as on the ground. Gravity is 0.21875 (0.0625 under water). While he rises slower than 4 px per step he
loses 1/32 of his horizontal speed on each step. A slope adds 0.125 × sine on foot, 0.3125 × sine rolling downhill and 0.078125 × sine uphill. The spin
dash leaves at 8 to 12 (Super 11 to 15).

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
| The real game with `reference.py` running free beside it (`play_physics.py`) | 30,222 | 0 |
| The option off with the game before this change, five acts, the whole state of the player | 10,633 | 0 |

Sources: the decompilations of Sonic Mania and of its engine, `Rubberduckycooly/Sonic-Mania-Decompilation` and `RSDKModding/RSDKv5-Decompilation`.
They were read, and compiled outside of the repository to check the reference; none of their code is here.

In the third row the reference gets the controls and what the ground did. It takes a speed from the game only where something that is not Mania's
gave one: a spring, the homing attack, a Drop Dash, a respawn.

Not proved yet: that every act can be finished. A test player that only runs, jumps and looks for a way, restarted from the furthest place it
stood, got through most of Splash Hill Act 1 (x = 14,343) and long parts of two other acts. It never reached a goal, and in the acts where it was
tried it got stuck with the original physics as well.

## Known differences from Sonic Mania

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

A result in which any step used classic physics is not sent to the online rankings, also when the option was turned off or the act resumed from a
checkpoint before the goal. The records in the save of the player are not separated.

## Tests

`ctest` runs `test_classic_physics` and `test_reference.py`. The other two need what is not in the repository:

    python3 runtime/common/classic_physics/tests/play_physics.py --game <lab build> --prepared <folder> --keys <platform_runtime.ini>
    python3 runtime/common/classic_physics/tests/check_sources.py --mania <folder>
