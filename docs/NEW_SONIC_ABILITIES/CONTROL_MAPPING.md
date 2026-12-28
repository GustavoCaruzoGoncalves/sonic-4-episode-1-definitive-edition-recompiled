# Controls and options

The abilities use only the buttons the game already reads. Names here are those of the PlayStation 3 controller.

| Move | Command |
|---|---|
| Drop Dash | jump, then press and hold the Drop Dash button in the air until Sonic lands |
| Peel Out | standing still, hold Up and press Cross; keep holding Up, then let go |

## Who gets which button in the air

The homing attack and the Drop Dash share Cross and Square. The player chooses:

| Choice | Homing attack | Drop Dash |
|---|---|---|
| Drop Dash on Square (default) | Cross | Square |
| Drop Dash on Cross | Square | Cross, pressed again after the jump |
| Off | Cross | none |

Circle does the same as Cross, as in the original game.

In the original, Square and Triangle both turn Sonic into Super Sonic. While the Drop Dash is on, only Triangle does. With it off, both do again.

On the keyboard defaults Cross is `Z`, Square is `A`. On an Xbox controller they are A and X.

## Where to choose

**Launcher, Gameplay page.** A page of its own, with ready-made modes at the top:

| Mode | Drop Dash | Peel Out | Super Sonic music |
|---|---|---|---|
| Original Game | off | off | special theme |
| New Features (default) | on Square | on | special theme |

Changing any option by hand shows the mode as custom. The modes cover gameplay only; graphics settings stay as they are.

**Menu inside the game.** The same three options, applied at once, even during an act.

Both write the table `[global_input.gameplay]` of the launcher configuration (`drop_dash`, `peel_out`, `super_sonic_music`). Files from before this option get the defaults.

## How the game is told

The launcher sets a variable only for what differs from the original (`launcher/src/gameplay.rs`):

```
SONIC4_DROP_DASH=square | jump
SONIC4_PEEL_OUT=1
SONIC4_SUPER_MUSIC=stage
```

`runtime/common/abilities/abilities.c` reads them. The exchange of buttons happens on the player's own button words, after the game's mapping (`assign_buttons` in `guest_hooks.cpp`), so the controller code is untouched and menus are not affected.

The benchmark (`PS3RECOMP_AUTO_BENCH`) always runs without the abilities. The module is built only for Linux and Windows.
