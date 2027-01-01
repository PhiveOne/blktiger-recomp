# Black Tiger

![Black Tiger, running in blktiger-recomp](images/blktiger.jpg)

| | |
|---|---|
| Board | Capcom, two Z80 (1987, Capcom) |
| Set | `blktiger` |
| Status | **Playable** on Windows. In a scripted game of one minute the translated program and the interpreter are identical: processors, memory, picture and sound |
| Romset | `blktiger.zip` |
| Program ROM | `bdu-01a.5e`, SHA-1 `f77c0d0ebf3e52a21d2c0c5004350a408b8e6d24` |
| Resolutions | 256×224 |

## Controls

| | Player 1 | Player 2 | Controller |
|---|---|---|---|
| Move | Arrow keys | Keypad 8, 2, 4, 6 | D-pad, left stick |
| Attack | S | Keypad 7 | A |
| Jump | D | Keypad 9 | B |
| Start / Coin | Enter / 5 | Keypad Enter / 6 | Start / Back |

## What it needed

- **Three processors.** Both Z80 programs are translated at every byte position, and the
  protection chip's (an i8751) too.
- **Keeping them in step.** When the main processor writes to another one, that one is
  first brought up to the same moment, as in MAME.
- **Interrupts** came one instruction later than in MAME. Corrected.
- **The sound chips** (two YM2203) give 298,000 samples a second. They are filtered down
  close to MAME's tone.
- **The picture** was the same as MAME's in 540 of 540 compared frames of play.

## Extras

Features not normally available in the arcade game, added by the port.

The board's DIP switches are in the port's menu, under **Game options**: press Esc to
open it. Most are read at power-on, so use **Reset game** after a change.

| Extra | What it does |
|---|---|
| **Coin A** | 4 Coins/1 Credit, 3 Coins/1 Credit, 2 Coins/1 Credit, 1 Coin/1 Credit, 1 Coin/2 Credits, 1 Coin/3 Credits, 1 Coin/4 Credits, 1 Coin/5 Credits. 1 Coin/1 Credit is the factory's |
| **Coin B** | The same choices as Coin A. 1 Coin/1 Credit is the factory's |
| **Flip Screen** | Off, On. Off is the factory's |
| **Test** | Off, On. Off is the factory's |
| **Lives** | 2, 3, 5, 7. 3 is the factory's |
| **Difficulty** | 1 (Easiest), 2, 3, 4, 5 (Normal), 6, 7, 8 (Hardest). 5 (Normal) is the factory's |
| **Demo Sounds** | Off, On. On is the factory's |
| **Allow Continue** | No, Yes. Yes is the factory's |
| **Cabinet** | Upright, Cocktail. Upright is the factory's |
| **Freeze** | Off, On. Off is the factory's |

**In every port**, on the other pages of the Esc menu:
- **States:** save states, nine slots with a picture of each (F7), and rewind (F8;
  off by default). On a controller LB saves and holding RB loads.
- **Cheats:** cheats for the main processor's RAM.
- **Controls:** rebindable keys and controllers, and rapid fire at 1 to 30 presses
  a second.
- **Graphics:** display shaders: sharp, CRT, smooth, LCD and monochrome.
- **Display:** the picture can be turned, for a monitor on its side.
- Fast forward: hold Tab.
- The ranking is kept after the game is closed, which the arcade board does not do.

## Known issues

- Play tested: the sound and the display shaders are confirmed. How far is not recorded.
- Cocktail play and the levels after the first are not checked.
- One or two frames can take too long when the window opens.
- A little more treble than MAME's recording.
- Test mode: three early frames are black where MAME shows white.
- The "1UP" row is cut at the top edge. The game draws it that way, also in MAME.
