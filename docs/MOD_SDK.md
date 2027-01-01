# Making mods

New to this? Start with [How to make a mod, step by step](MAKE_A_MOD.md) ([Português](MAKE_A_MOD.pt-BR.md)). This page is the reference.

A mod is a folder. What the mod loader of the PC version reads works here as it is ([MODS.md](MODS.md)). A second file, `sdk.ini`, and a script
add what only this version has: options for the player, dependencies, changes of data and code in Lua. The PC mod loader does not read them, so
one folder can be a mod for both versions.

```
My mod/
  mod.ini            Name=, Author= or Authors=, Version=, Description=     (as on PC)
  sdk.ini            options, dependencies, patches                          (only here, optional)
  script.lua         code that runs in the game                              (only here, optional)
  G_COM/...          files, in the PC or the console format                  (as on PC)
  CONSOLE/G_COM/...  files that go into the game exactly as they are         (only here, optional)
```

The same mod works on Windows, Linux, Android and Nintendo Switch.

## Start

In the launcher, *Settings > Mods*, turn on **I make mods**:

- **How to make a mod** opens the step by step guide.
- **Create a mod** makes a folder with an example in `Mods`. Turn it on, start the game, change it, start again.
- **Take out the game's files** writes your copy of the game to `Game files`, laid out as in a mod: about 6,600 files, 600 MB. Do not give them to others.
- **Open Folder**, on a computer, shows the files of a mod.
- **Check** says what is wrong with a mod: mistakes in `sdk.ini`, files that the game does not have, formats it cannot read.
- **Pack as a ZIP** makes the file to give to others, in `Mods packed`.
- Under each mod the page shows what its script printed the last time, and its errors.

Without the launcher, from the source code:

```bash
cargo run --release --features tool --manifest-path l10n/Cargo.toml -- mod-new "Mods/My mod"
cargo run --release --features tool --manifest-path l10n/Cargo.toml -- mod-check "Mods/My mod" <data.cpk>
cargo run --release --features tool --manifest-path l10n/Cargo.toml -- mod-pack "Mods/My mod" my-mod.zip
cargo run --release --features tool --manifest-path l10n/Cargo.toml -- extract <data.cpk> <folder> G_COM/PLY
```

## Files

Put a file where the game has it. An archive (`.AMB`, `.CSB`, `.CPK`) is a folder. Textures, models, animations, effects and sounds can be the PC
version's or the console's; [MODS.md](MODS.md) has the list of formats.

With a script, a patch or another level the results of the player are not sent to the online rankings; with only textures, models and sounds they are.

`CONSOLE/` is for everything else: levels, collision, object placement, menus, texts. A file there replaces the game's without being looked at. It can be a file
inside an archive or a whole archive. A wrong one can stop the game.

## sdk.ini

```ini
id = author.my-mod              ; how other mods name this one; without it, the name of the folder
sdk = 1                         ; the version of this interface that the mod needs
requires = base.mod >= 1.2, other.mod
conflicts = some.mod
script = script.lua             ; this name is found without the line

[option rings]                  ; a number: a slider
name = Rings at the start
name[pt-BR] = Anéis no início
help = Given in every act
range = 0 to 100 step 5
default = 10

[option colour]                 ; one of several: a list
values = blue: Blue, red: Red
values[pt] = blue: Azul, red: Vermelho

[option hard]                   ; neither: a switch
default = false

[folder Variants/Red]           ; its files take part, as if they were at the top, only with this value
when = colour = red

[patches]                       ; data of the game, in hexadecimal: address: old > new
0x003A7330: 3F800000 > 3F000000

[patches when hard = true]
0x003C0000: 0001
```

The launcher shows the options under the mod. Names can be translated with a language in brackets. A mod that needs another starts after it. The launcher says when one is
missing, too old or in conflict; it does not turn anything off.

A patch with an old value is applied only where that value is found, and reported otherwise. The address is the one in the PlayStation 3 program
(`NPEB00153`, 01.00), in big endian. A patch of *code* (`0x10000` to `0x24B0D8`) does nothing, because the code was translated to the processor of each platform: use a hook.

Write the European address even for players of the American, Japanese and Asian editions ([REGIONS.md](REGIONS.md)): there it is changed to the place of the same thing before the
mod starts. That covers `[patches]`, and in scripts every number written as `0x` and eight digits (`0x003C5684`) that does not end in `0000`, and shorter ones right inside `mem.u32[...]` or as the first argument
of `hook`, `before`, `after`, `call`, `patch`, `bytes`, `write` and `string`. An address made by adding numbers is not seen: write the base with eight digits. The few places
that an edition does not have are reported in the log. Files (textures, levels, sounds) are the same in all of them.

## Scripts

Scripts are in Lua 5.4. One runs once when the game starts and says what it wants to be called for. Each mod has its own globals.

```lua
game.on("player", function(player)          -- Sonic was put in an act
    player.rings = mod.options.rings
end)

game.before("player_lose_rings", function(call)
    if mod.options.hard then return end
    return false                             -- the game's function does not run
end)
```

### Events: `game.on(name, function)`

| Event | Called with | When |
| --- | --- | --- |
| `start` | | all scripts are loaded |
| `step` | | 60 times per second, also in menus |
| `act` | number of the act | an act is about to load |
| `player` | player | he was put in an act: start, retry, checkpoint |
| `player_step` | player | before the game moves him; `return false` and it does not |
| `player_after` | player | after it moved him |
| `hit` | player, object or nil | something hurts him; `return false` and it does not |

`game.wait(steps, function)` calls once, later. `game.every(steps, function)` repeats until the function returns `false`.

### The player and objects

`game.player` is the player, or `nil` outside an act. Positions are in pixels, speeds in pixels per step, times in steps, angles in degrees.

- Player: `x` `y` `speed_x` `speed_y` `ground_speed` `angle` `rings` `character` `action` `sequence` `blink` `invincible` `input_lock` `target` `held` `pushed` `flags`
  `move_flags` `display_flags` `hit_flags` `jump_height_cap` `number` `address`; to read only: `on_ground` `facing_left` `super` `dead`. Methods: `player:set_action(n)`, `player:set_sequence(n)`.
- `for object in game.objects(kind) do`: everything in the act; without `kind`, all. An object has `x` `y` `speed_x` `speed_y` `kind` `status` `parent` `placed` `main` `step` `draw`
  `move_flags` `display_flags` `address`. `main`, `step` and `draw` point to the functions that run it. `game.object(address)` gives one by its address.
- `game.act` is the number of the act; it can be changed in the `act` event. `game.steps` counts steps. `game.sound("Ring1")` plays a sound of the game by name. `game.seconds()` is a clock.

### Hooks: `game.hook(where, function(call) ... end)`

`where` is a name from the table or the address of a function. The hook runs in place of the function. `call[1]`, `call[2]`... are its arguments, `call.f[1]`...
the floating-point ones, `call.original()` runs the function, and `call.result` is what it gives back. All can be changed.

- `game.before(where, f)`: `f` first, then the function, unless `f` returns `false`.
- `game.after(where, f)`: the function first.
- `game.call(address, ...)` calls any function of the game.
- `game.callback(f)` gives an address to put where the game expects a pointer to a function, such as `object.main`.

When several mods hook the same function, the one that counts most runs first and reaches the others through `call.original()`.

Functions with a name:

| Name | Address | |
| --- | --- | --- |
| `player_reset` | `0x0008B58C` | `call[1]` player: back to a plain state |
| `player_set_speeds` | `0x0008B738` | `call[1]` player, `call[2]` not 0: under water |
| `player_lose_rings` | `0x0008B808` | `call[1]` player, `call[2]` how many |
| `player_set_action` | `0x0008C704` | `call[1]` player, `call[2]` action (animation) |
| `player_super_end` | `0x0008DD3C` | `call[1]` player: Super Sonic runs out of rings |
| `player_goal` | `0x0008DED0` | `call[1]` player: passes the goal |
| `player_created` | `0x0008E354` | `call[1]` player: a new act, a retry, a checkpoint |
| `player_hit` | `0x0008ED44` | `call[1]`, `call[2]`: contact boxes, the owner at +0x1C |
| `player_timers` | `0x0008F824` | `call[1]` player, once per step: timers and the homing target |
| `player_homing_effect` | `0x00092E9C` | `call[1]` player |
| `player_reticle` | `0x0009302C` | `call[1]` player: the mark on the homing target |
| `player_set_rules` | `0x000962D8` | `call[1]` player: rules of the sequences, by character |
| `player_restart` | `0x00099B54` | `call[1]` player: starts the act again |
| `player_set_sequence` | `0x0009ADDC` | `call[1]` player, `call[2]` sequence |
| `player_step` | `0x0009D3BC` | `call[1]` player, once per step, before the game decides what he does |
| `act_load` | `0x000B0038` | the act about to be loaded is in game.act |
| `sound_play` | `0x000CBB98` | `call[1]` name of the sound, `call[2]` handle or 0 |
| `super_music` | `0x000CC2DC` | Super Sonic's theme starts |
| `step` | `0x00149468` | the main loop waits for the next step |

By address, a hook can be put on these and on 3,784 more: every function that the game only reaches through pointers, which are the ones that run enemies,
objects, bosses and screens. A function that others call directly needs a line in `runtime/common/mods/functions.txt` and a new build; `game.hook` says so. Open an
issue or a pull request for one that you need.

### Memory

- `mem.u8[address]`, `s8` `u16` `s16` `u32` `s32` `u64` `f32`: read and write. `mem.bytes(address, count)`, `mem.write(address, text)`, `mem.string(address)`.
- `mem.alloc(size or text)`: room of the mod in the game's memory, up to 16 MB for all mods. It is not given back.
- `mem.patch(address, [old,] new)`: as in `sdk.ini`.
- `mem.struct({ name = { offset, kind } })`: gives a function that turns an address into an object with those fields. Kinds: those above, `fixed` (1/4096) and `angle`.

### The controller

`pad.is_held(pad.cross)`, `pad.is_pushed(...)`, `pad.press(button, steps)` and `pad.block(button)`. Buttons: `cross` `circle` `square` `triangle` `l1` `r1` `l2` `r2` `l3` `r3` `start` `select` `up` `down` `left` `right`.

### The mod

- `mod.options.<name>`: what the player chose: a number, a text, or `true`/`false`. `mod.id`, `mod.name`, `mod.version`.
- `mod.save(table)` and `mod.load()`: kept between sessions, apart from the game's own save.
- `mod.read("file")`: a file of the mod. `require("folder.file")`: another script of it. `print(...)`: a line in the launcher.
- What the script returns is in `mods["its id"]` for the mods that start after it.

### Limits

- A script cannot reach files outside its mod, the network or programs of the system.
- One that takes more than 2 seconds at once is stopped. After 5 errors its hooks and events are off until the next start; the game goes on.
- All scripts together have 192 MB.
- Hooks run in the game's main thread. A function that the game runs in another thread is not hooked there.

## What cannot be done

- **Shaders** of the PC version (`.VSH`, `.PSH`) are programs for Direct3D.
- **`.dll`, `.exe` and `.ips` files** change the PC program, which is not here. Patches of the physics are translated, and a few other known ones are recognised and replaced by a script that does the same
  (`known` in `l10n/src/sdk.rs`). The others have to be written again as a script.

## How it works

`l10n/src/sdk.rs` reads `sdk.ini` and the choices (`Mods/mods.options`) and writes `mods.run`; the launcher gives its path in `SONIC4_MODS_RUN`.
`runtime/common/mods/script.cpp` starts Lua when the game's heap is ready, and `prelude.inc` is everything a script sees. `apply_guest_hooks.py`
puts a test in front of the functions of `functions.txt`; for those behind pointers the table of functions is changed, which costs nothing. Without
such a mod no script engine is started.
