# Super Sonic music

When Sonic becomes Super Sonic the game silences the stage and plays his theme (`func_000CC2DC`). The option **Super Sonic Music**, on the Gameplay page of the launcher and in the menu inside the game, chooses between that theme and keeping the stage music.

## Choices

| Launcher | Environment | Behaviour |
|---|---|---|
| Special Theme | variable absent | original game |
| Keep Stage Music | `SONIC4_SUPER_MUSIC=stage` | stage music stays |

The option changes only the music of the transformation. Sound effects, invincibility, extra life and the rest of the audio stay as they are.

## Implementation

`SONIC4_UW_HOOK(000CC2DC)` skips the original call when stage music is kept. The matching restore at the end of the transformation then does nothing, because it only acts on what the start call did.

The invincibility jingle normally gives way to the Super Sonic theme. When that theme does not play, `SONIC4_UW_HOOK(0008F824)` ends the jingle with the power-up's own stop (`func_000CC920`) once Super Sonic is active and invincibility has run out.

The launcher writes the variable only for Keep Stage Music (`launcher/src/gameplay.rs`). The default remains the special theme.

## Tests

`play_tests.py` becomes Super Sonic on Casino Street, then runs the rings out:

- special theme: music flags `0x02` and `0x40` during the transformation, stage music back afterwards;
- keep stage: flags `0x42` never set, stage music still playing after the rings run out.
