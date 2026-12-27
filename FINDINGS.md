# FINDINGS — blktiger-recomp

Lessons learned while recompiling Black Tiger. Newest last.

## Hardware / MAME facts that mattered

- Main Z80 6 MHz: 384 cycles a line, 262 lines, 59.637 Hz. The i8751 at 8 MHz runs one machine cycle per 9 main
  cycles. The main CPU's interrupt comes at lines 112 and 240; the picture is drawn whole at line 240.
- Both Z80 ROMs are small enough to translate at every byte position; positions with the same instruction share a body
  (623 in all), so no refine roots are needed.
- Writes from the main CPU to the sound latch, the sound reset and the MCU latch must first bring the other processor up to the
  main CPU's clock, or the handshake drifts from MAME's.
- **Coin lockout:** MAME by default models the lockout coil, so a coin inserted during play is ignored. The port takes
  it, which equals MAME with "Coin Lockout Hardware Present" set to No. Set that before comparing a route with such a coin.
- The game's text row 0 lies against the top edge of the visible area: the first line of "1UP" is cut in MAME too.

## Z80 core

- The pinned superzazu core took an interrupt one instruction later than MAME: `build.py` patches the build's copy to check
  at the start of a step. IX and IY are 0xffff after reset, as MAME's.

## Sound

- ymfm's `ym2203` has **four** outputs: FM and the three SSG channels. All four of both chips are mixed at 0.15.
- At `OPN_FIDELITY_MED` the chips give 298 kHz. Averaging 6 samples let too much treble through; a 128-tap windowed sinc
  decimates to 49,715 Hz. MAME's recording is still softer (2.3 dB at 10-16 kHz, 4.9 dB above): probably its own
  resampler, not proven.
- `ymfm_saved_state(buffer, true)` empties the buffer it is given: save each chip into its own vector, then join them.
