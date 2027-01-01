# Recomp Options: the settings screen inside the game

The game's own **Help & Options** has a fifth entry, *Recomp Options* (*Opções do Recomp*, and so on in the 16
languages). It is in the main menu and in the pause menu. The screen is drawn by the game with its own window, buttons,
bar, signs, sounds and transitions; only the texts are new, in the lettering of the game's textures.

- **Up and down** choose, **left and right** change (hold to repeat), **confirm** opens or goes to the next value,
  **back** returns. Keyboard, controller and touch buttons work as in the rest of the game.
- The line under the list says whether the option applies **at once** or **the next time the game starts**. What was
  changed and still waits for a start is yellow.
- **Restore defaults** is the last line of every page and resets that page.
- On the Switch, the first step away from the default settings asks first, as in the launcher, and a note stays on the
  screen while they are not the default ones.

## One set of settings

The game keeps no copy of the settings. It reads and writes the files the launcher uses: `launcher_config.toml`,
`perf_overlay.conf`, `glyphs.conf` and `graphics_live.conf`. The music and effects volume are those of the game's save,
the same as in its Settings screen. A launcher that is open shows a change made in the game within half a second.

The game also knows no option by name. Each time it starts, `launcher/src/game_menu.rs` writes a description
(`Config/game_menu.tsv`) with what this platform and this machine support, and the game shows that. What a value does to a file is not
written by hand: it is found by saving the launcher's settings with and without it. A new option of the launcher needs one
entry there.

Without the description (the game started without the launcher) the entry does not appear.

## What is in it

| Page | At once | Next start |
|---|---|---|
| Picture | | preset, renderer, graphics card, display mode, resolution, PS3 resolution, aspect ratio, ultrawide |
| Image quality | anisotropic filtering, output filter | anti-aliasing, shader quality |
| Performance | presentation (V-Sync), frame limit | automatic graphics, multithreaded RSX, shader mode and workers, pipeline cache |
| Performance overlay | everything it shows, layout, position, size, opacity, colours, key | MangoHud (Linux) |
| Audio | music, effects, mute | sound output, buffer, downmixer |
| Controls | button icons, keyboard on or off, whose motion sensors to use (Android: controller or device) | confirm button |
| Game | Drop Dash, Peel Out, run with arms back, Super Sonic music, physics, achievement notices | language |
| Advanced | extra frame wait, strict GPU sync, full barrier, FPS log | draw batching, native mesh drawing (not on the Switch), direct presentation, guest shaders, strict rendering, colour and depth buffer options |

"At once" for the picture is for Vulkan. With OpenGL, and on the Switch, more of them wait for the next start, and the screen says so.
A platform sees only what it has: no renderer or graphics card on Android and Switch, no MangoHud outside Linux.

## What stays in the launcher

| Setting | Why |
|---|---|
| Automatic measuring | It closes and opens the game several times |
| Clearing the shader cache | The running game is using those files |
| Typing a custom frame limit or resolution | The game has no text entry; a custom value is shown and kept |
| Touch button layout (Android, Switch) and controller mapping (Switch) | They have their own editors |
| Keys and buttons on PC | There is no remapping in the project |
| Volume of the achievement sound | The sound is not mixed by the game |
| MangoHud's own file | It is a text file of another program |
| Account, updates, folders, import | They are not settings of the game |

## Files for the game

`game_menu.tsv`: UTF-8, fields separated by tabs, first line `S4MENU 1`.

| Line | Fields |
|---|---|
| `S` | kind (`toml`, `conf`, `ini`, `game`), path. A settings file; counted from 0 |
| `T` | key, picture. A text of the screen itself |
| `C` | id, picture chosen, picture not chosen, title, help. A page; the options after it belong to it |
| `O` | id, `live`/`restart`, `list`/`toggle`/`level`, group, value at the start, default value, picture, help |
| `V` | picture, help (-1: the option's), changes, variables. A value of the option before it |
| `#` | hash of the texts: the pictures are drawn again only when it changes |

Changes are separated by the byte 0x1F: `file:table:key=value`, or `+=`/`-=` for one element of a list. With `!` in front the
change is written but not used to recognise the value. Variables: `NAME=value`, or `-NAME` to remove.

`game_menu.tsv.tex`: the pictures, packed, 1.5 pixels per unit of the game's 960×720 canvas.

## Code and tests

- `runtime/common/settings_menu/menu_model.cpp`: files and values. Test: `menu_model` in ctest.
- `runtime/common/settings_menu/guest_hooks.cpp`: the screen. Hooks go through `runtime/common/ultrawide`.
- `launcher/src/game_menu.rs`: what is offered. Its tests compare every value with what the launcher would save.
