# Animations and effects

Sonic 4 Episode I draws a 3D model, not sprites. The abilities add no animation file, model, texture or sound. The one pose that is not the game's, the [run with the arms back](RUN_ANIMATION.md), is worked out while the game runs. Everything else on screen is already in the player's own copy of the game. Nothing was taken from Sonic CD or Sonic Mania.

An earlier version had poses made for this project. They were removed, with the tools that made them.

## What is used

| Moment | Action | Effect |
|---|---|---|
| Drop Dash, first 19 steps | 39, jump ball | the game's jump ghost |
| Drop Dash, charged | 27, rolling ball, rate 2.5 to 5.5 | the glowing shell of the roll |
| Drop Dash, released | 27, in the roll | dust and trail of the Spin Dash |
| Peel Out, start | 19, walk | |
| Peel Out, middle | 21, run | |
| Peel Out, full | 22, figure-eight dash, rate 2.0 | the blur of the feet (Sonic only) |
| Peel Out, launch | 21 or 22 by speed | dust and trail of the Spin Dash |

Facing left uses the game's left-hand versions.

## Two details

- The game sets the animation rate on every step inside `0009D3BC`. The rate of the abilities is written after that function, or it would have no effect.
- The shell of the roll and the ghost of the jump end by looking at the sequence. While the Drop Dash is charged, their update functions (`00092354`, `00092560`, `0009273C`) see a roll, so the shell stays and the ghost goes. The sequence is put back right after.

## Sounds

Charge and release are the game's two Spin Dash cues.
