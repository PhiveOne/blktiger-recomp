# Known issues

A working log of bugs under investigation, kept so another model or session can pick one up where the last left off.
Each entry has the symptom, how to reproduce it, what has been found or ruled out, the current state, and what to do
next. When the user has confirmed a fix in the running game, mark it resolved.

No ROMs, saves, states or logs go in here; refer to them by where they live on this machine.

## Open

### B1. Test mode: three early frames are black where MAME shows white (OPEN, harmless)

- **Reproduce:** DIP *Test* on, compare the first seconds with MAME.
- **Found:** MAME's palette starts white and the port's black; the game has not written its palette yet. Every later
  compared frame is identical.
- **Next:** nothing needed unless a real board is known to show white.

### B2. A hitch or two when the window opens (OPEN)

- **Symptom:** one to two frames of 28-37 ms in the first five presents; some name "emulate" as the slow part. Two early
  runs also had 5 and 8 hitches, with 1 and 2 audio underruns, while the window's focus and fullscreen state were changing.
- **Ruled out:** the board model alone never takes more than 1.42 ms a frame (10,800 frames).
- **Next:** see whether the owner notices it; compare with a sibling port's `[perf]` lines at start.

### B3. Slightly more treble than MAME's recording (OPEN)

- **Found:** +2.3 dB at 10-16 kHz, +4.9 dB above 16 kHz against MAME's `-wavwrite`; see FINDINGS, Sound.
- **Owner (2026-12-26):** "sound good"; the treble was not mentioned.
- **Next:** the owner's ear decides; a gentler filter goes in the decimator in `runtime/bt_machine.c`.

## Resolved

_None recorded._
