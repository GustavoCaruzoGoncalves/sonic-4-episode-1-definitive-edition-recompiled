# Drop Dash, Peel Out and Super Sonic music

Sonic 4 Episode I Recompiled has a Drop Dash as in Sonic Mania, a Peel Out as in Sonic CD, and an option to keep the stage music while Super Sonic. All platforms.

## What a player can do

1. Open **Gameplay** in the launcher, or the menu inside the game.
2. Pick **Original Game** or **New Features**, or set each option by hand.
3. Drop Dash: jump, press its button in the air and hold until landing.
4. Peel Out: standing still, hold Up and press Cross, then let go of Up.

The Drop Dash is on Square, or on Cross with the homing attack moved to Square. There are no extra keys. While the Drop Dash is on, Triangle turns Sonic into Super Sonic and Square does not.

## How it sits on the game

The abilities are hooks on the recompiled player. Landing, roll, run, slopes, walls, loops, damage, animations, effects and sounds are the game's own. One player sequence was added, the preparation of the Peel Out. The simulation stays at 59.94 Hz, and global run, jump and Spin Dash are unchanged: a play of 2400 steps that never uses the abilities is the same, step for step, with them on and off.

This replaces a first version with its own poses and its own keys, which did not look right and asked for buttons the game does not use.

## Documents

- [CONTROL_MAPPING.md](CONTROL_MAPPING.md)
- [DROP_DASH_IMPLEMENTATION.md](DROP_DASH_IMPLEMENTATION.md)
- [PEEL_OUT_IMPLEMENTATION.md](PEEL_OUT_IMPLEMENTATION.md)
- [RUN_ANIMATION.md](RUN_ANIMATION.md)
- [SPRITE_ASSETS.md](SPRITE_ASSETS.md)
- [SUPER_SONIC_MUSIC_OPTION.md](SUPER_SONIC_MUSIC_OPTION.md)
- [TEST_RESULTS.md](TEST_RESULTS.md)

## Limits

- Android and Switch compile the same module since 1.0.0. The runs in TEST_RESULTS.md were on the PC.
- The Windows build was played under Wine, not on a real Windows machine.
- The New Features mode is the default, also for people who already use the launcher.
- The lab driver (`SONIC4_ABILITIES_LAB`) is for tests and is off in a normal build.
