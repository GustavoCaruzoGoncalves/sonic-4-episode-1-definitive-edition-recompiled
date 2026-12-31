# How to make a mod, step by step

[Português (Brasil)](MAKE_A_MOD.pt-BR.md)

You do not need to know how to program. This page makes three small mods, from the easiest up:

1. [Sonic in another color](#1-sonic-in-another-color) (a picture)
2. [Your song in the first act](#2-your-song-in-the-first-act) (a sound)
3. [A new move for Sonic](#3-a-new-move-for-sonic) (a few lines of code to copy)

A mod is a folder with only the files that you change. The game itself is never touched: turn the mod off and everything is as before.

Use a computer (Windows or Linux) to make it. The finished mod works on Windows, Linux, Android and Nintendo Switch.

## Before you start

1. Open the launcher and go to *Settings > Mods*.
2. Turn on **I make mods**. New buttons appear.
3. Press **Take out the game's files** and wait for the message at the bottom: it takes a few minutes and about 600 MB. They go to the folder `Game files`, next to the
   folder `Mods`. This is where you get the originals. They belong to SEGA: use them as a base, but do not give them to others.

## 1. Sonic in another color

You need a picture editor that opens `.DDS` files, such as [GIMP](https://www.gimp.org) (free).

1. Press **Create a mod**. The folder of the new mod, `My mod`, opens.
2. Delete `script.lua` and `sdk.ini`: a mod of pictures does not need them.
3. Open `mod.ini` in a text editor and write a name and yours:

   ```ini
   Name=Green Sonic
   Authors=Me
   Version=1.0
   ```

4. In the folder of the mod, make the folder `G_COM`, inside it `PLY`, and inside that `SON_TEX.AMB`. Yes, a folder with a dot in its name. It has to be the same path as in `Game files`:

   ```
   My mod/
     mod.ini
     G_COM/
       PLY/
         SON_TEX.AMB/
           CHR_SONIC_BODY01_DIF.PNG      <- you make this one in the next step
   ```

5. In GIMP, open `Game files/G_COM/PLY/SON_TEX.AMB/CHR_SONIC_BODY01_DIF.DDS`. It is Sonic's skin. Change the color with *Colors > Hue-Saturation*, or paint over it.
6. Export it (*File > Export As*) as `CHR_SONIC_BODY01_DIF.PNG` to the folder of step 4. The name has to be the same; only the ending changes.
7. In the launcher, turn the mod on and press **Check**. It should say *Nothing wrong was found*.
8. Start the game. Sonic is green. The ball he turns into on the ground is another picture, `CHR_SONIC_SPIN_DEF`, and is still blue: do the same with it.

To change something else, do the same with another file. In the same folder:

| File | What it is |
| --- | --- |
| `CHR_SONIC_BODY01_DIF` | Sonic's skin |
| `CHR_SONIC_SHOES_DIF` | shoes |
| `CHR_SONIC_CLOTH_DIF` | gloves, socks and the soles of the shoes |
| `CHR_SONIC_EYE_DIF_L`, `CHR_SONIC_EYE_DIF_R` | eyes |
| `CHR_SONIC_SPIN_DEF` | the ball he turns into |

Look around in `Game files` for the rest: `G_ZONE1` to `G_ZONE4` are the zones and `DEMO` has the menus.

## 2. Your song in the first act

The game plays `.adx` files. [FFmpeg](https://ffmpeg.org) (free) makes them from an MP3 or WAV.

1. Press **Create a mod**, delete `script.lua` and `sdk.ini`, and fill in `mod.ini`, as before.
2. In the folder of the mod, make this path. As before, each part is a folder:

   ```
   SOUND/SONICDL_SNG01/Synth/materials/S4EP1_00_Z1A1_Normal_Mixed4816_wav.aax
   ```

3. Each song has two files: `Intro.adx` plays once and `Loop.adx` repeats after it. Put your song in the folder of step 2, open a terminal there and run these two lines. The first makes your
   song the part that repeats; the second makes a very short silent start:

   ```bash
   ffmpeg -i song.mp3 -ar 48000 -ac 2 -map 0:a -c:a adpcm_adx Loop.adx
   ffmpeg -f lavfi -i anullsrc=r=48000:cl=stereo -t 0.1 -c:a adpcm_adx Intro.adx
   ```

4. Delete `song.mp3` from the folder of the mod, turn the mod on, press **Check** and play the first act.

The other songs are in `Game files/SOUND/SONICDL_SNG01/Synth/materials`. `Z1A1` is zone 1, act 1. Each act also has a `Speedup` song, for when Sonic has the speed shoes; change it too, or the original
plays then.

## 3. A new move for Sonic

This one gives Sonic rings at the start and lets him fall slowly while you hold Up. It also shows how to add options that the player changes in the launcher.

1. Press **Create a mod** and fill in `mod.ini`. This time keep the other two files.
2. Open `sdk.ini`, delete everything and paste this. Each `[option ...]` is a setting that the launcher shows under the mod:

   ```ini
   id = yourname.glide
   sdk = 1

   [option rings]
   name = Rings at the start
   range = 0 to 100 step 5
   default = 50

   [option glide]
   name = Hold Up in the air to fall slowly
   default = true
   ```

3. Open `script.lua`, delete everything and paste this. Lines that begin with `--` are notes for you:

   ```lua
   -- Sonic was just put in an act.
   game.on("player", function(player)
       player.rings = mod.options.rings
       print("started with", player.rings, "rings")
   end)

   -- 60 times per second, before the game moves him.
   game.on("player_step", function(player)
       if mod.options.glide and not player.on_ground and pad.is_held(pad.up) then
           player.speed_y = math.min(player.speed_y, 1)
       end
   end)
   ```

4. Turn the mod on, press **Check** and play. Jump and hold Up.
5. Go back to the launcher. Under the mod is what `print` wrote, and the mistakes in the script, if any, with the number of the line.

Now change a number and start the game again: `1` is how fast he falls. Everything a script can do is in [MOD_SDK.md](MOD_SDK.md).

## Give it to others

1. Press **Pack as a ZIP**. The file is in the folder `Mods packed`, next to `Mods`.
2. Others press **Install a mod** in the launcher and choose the ZIP. This is also how you take it to your phone or Switch: copy the ZIP there and install it.
3. You can publish it on [GameBanana](https://gamebanana.com). Say that it needs Sonic 4 Recompiled if it has a script or options: the PC version of the game reads only the pictures, sounds and models.

Do not put files of the game in it that you did not change.

## If it does not work

| What happens | What to do |
| --- | --- |
| **Check** says *nothing in it is used* | The names of the folders are not the ones of `Game files`. Compare them one by one. |
| Nothing changed in the game | Is the mod on? Did you start the game again? Changes take effect only at the start. |
| *Left out, not in this version of the game* | A folder or file name is wrong. Compare it with the path in `Game files`. |
| *Left out, damaged or in another format* | The picture or sound was saved in another format. Export it again as PNG, or as ADX with the lines above. |
| Another mod wins | When two mods change the same file, the one higher in the list is used. Press **Move Up**. |
| A line with `error` under the mod | A mistake in the script. The number is the line in `script.lua`. |
| The game stops when it starts | Turn the mod off, start the game, and put your changes back one at a time. |

Still stuck? Ask on the project's [Discord](https://discord.gg/qnPu3VTdqx).

## Where to go next

- [MODS.md](MODS.md): all formats of files that can be used.
- [MOD_SDK.md](MOD_SDK.md): options, dependencies, patches and everything for scripts.
