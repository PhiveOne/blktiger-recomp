# PROGRESS — blktiger-recomp

Static recompilation of `blktiger.zip` (MAME set `blktiger`, Capcom 1987), structured after `C:\agent\ajax-recomp`.
Started and last updated 2026-12-26. Played by the owner 2026-12-26: sound and shaders good.

## Current state

| Area | State |
|---|---|
| Romset reader (`romset.py`) | Done: every ROM matched by CRC + SHA-1, regions assembled as MAME does. PROMs are read but unused, as in MAME. |
| Native code (`codegen.py`) | Done: 294,812 main and 32,768 sound Z80 positions sharing 623 bodies; 33 MCU instructions. The refine route finds nothing left to translate. |
| Board model (`bt_machine.c`, `bt_mcu.c`, `bt_ym.cpp`) | Done: maps, banks, latches, interrupts at lines 112 and 240, both background shapes, sprites, text, flip screen, two YM2203. |
| Runner (`runtime/host`) | The family's `rh_*` modules, unchanged; `bt_runner.c` / `bt_host.c` adapted from ajax-recomp. |
| Pipeline | Drag-and-drop, `rebuild.bat` and `UPDATE_RUNNERS.bat` run; a full recompile takes about 15 s. |

## What was checked (2026-12-26)

- **Native = interpreters** over 3,600 frames (CPU, RAM, picture, sound); 0 instructions interpreted.
- **Picture against MAME**, same scripted inputs, one frame in 60: 540 of 540 identical on the current code (first
  level, a second coin and continue, two other routes), attract 181 of 181, flip screen 49 of 49, test mode 41 of 44
  (KNOWN_ISSUES B1).
- **Sound against MAME:** RMS per second mostly within a few %; compared by numbers, not by ear.
- **States:** a run resumed from a save is identical to the uninterrupted one.
- **In a window** (Vulkan, vsync, keyboard): coin, start, moving, attack; Esc menu; saving and loading slot 1 from the
  menu; F7 browser; F8 rewind (off by default). No audio underruns in the last four runs; 0 to 2 hitches each, at the
  start.
- **High scores:** a changed ranking (poked into RAM, headless) is saved, and is back in RAM and on screen at the next
  start.
- **Speed:** a frame takes 0.44 ms on average, 1.42 ms at most (10,800 frames, board model alone).

## New drag-and-drop front end, GPL (2026-12-26)

`dragdrop/` was written new (GPL-3.0-or-later) in place of the older PolyForm one: `frontend.py`, the same file in every
sibling project, a short `blktiger_dragdrop.py` and `boot_test.py` on it, and the `.bat`. It is used as before. `RECOMP_NOPAUSE=1`
skips the key press at the end. Checked with a real romset, bad files and a folder.
The licence notes say so. No PolyForm code is left in the current files, so the project is GPL-3.0 as a whole.

## Not checked

Playing with the controller (it is detected), player 2 and cocktail play, levels after the first, cheats, DIP changes
from the menu.

Confirmed by the owner in the running game (2026-12-26): the sound ("sound good") and the display shaders ("work"; which
ones is not recorded).

## Next steps

1. The owner plays on: controller, pacing, later levels (sound and shaders are confirmed, see above).
2. Compare later levels with MAME (a save state in each, `--state FILE` for the verify pass).
