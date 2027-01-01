# Run with arms back

At top speed Sonic throws his arms behind him, as in the classic games' fastest run. It is only a look: speed, jumps, hit boxes and controls are the same with and without it, and it needs no Peel Out.

## Choices

| Launcher and in-game menu | Environment | When |
|---|---|---|
| Never | variable absent | the original animation |
| At Top Speed (default) | `SONIC4_RUN_STYLE=top` | while his feet draw the figure eight (action 22), also while a Peel Out is being prepared |
| On Every Run | `SONIC4_RUN_STYLE=always` | also in the slower runs (actions 20 and 21); not when he walks |

The launcher's *Original Game* mode sets Never. A settings file from before this option, with Drop Dash and Peel Out both off, is taken as Never too. The option applies at once from the menu inside the game.

Super Sonic keeps his own animation at these speeds.

## How it works

The game has no such pose, and no file is added or changed. Each time Sonic is drawn, the game evaluates his animation into one turn per bone. Right after that (`SONIC4_UW_HOOK(000D8558)` in `guest_hooks.cpp`) the bones of the arms, hands and fingers get other turns, worked out in `run_pose.h` from the skeleton of the model that is loaded. Legs, body and head stay those of the game's animation.

- The arms point behind the body, not behind the chest, so one pose serves the three animations of the run. It turns with him in loops, on slopes and to the left.
- They come in and go out over 10 steps. When the game itself changes to another animation without a passage, as from the jump to the ball, they stop at once.
- Outside a change of animation the game sends the graphics side only the name of the animation. While the arms are changed, drawing is told that a change is going on (`SONIC4_UW_HOOK(000D88DC)`), so it sends the bones; the value is put back right after.
- A model whose arms are not numbered as in the game's Sonic, as a mod may bring, is left alone.

## Tests

- `test_abilities`: the variable, the passage in and out, and that both arms point behind for every lean of the chest and on their own side.
- `play_tests.py`, "arms behind" and "arms, super sonic": Peel Out to both sides, a slower run, a jump and a hit out of it, every run, turning it off in the act, and Super Sonic. "arms behind, always" plays 2400 steps and compares them with the original: the player does the same on every one.

31 December 2026, Linux: all of the above passed, with the rest of `play_tests.py`. Looked at in pictures of the game: both sides, a loop, a jump and landing, the slower run with "On Every Run", and Super Sonic. 1 January 2027: also seen in the game on Windows under Wine, on a Moto G9 Play and on a Switch V1. The Classic iPhone Sonic keeps his own run.
