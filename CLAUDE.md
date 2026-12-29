# CLAUDE.md — blktiger-recomp

Static recompiler for Capcom's Black Tiger (MAME set `blktiger`), structured after `C:\agent\ajax-recomp`.

## What this repo is

- `recompiler/blktigerrecomp/` — Python. `romset.py` reads `blktiger.zip` (CRC + SHA-1), assembles MAME's regions and
  holds the input/DIP/high-score tables; `codegen.py` writes the native steps: both Z80s at every byte position
  (`z80_aot.py`) and the MCU by traversal; `build.py` writes the game header, `board.pack`, CMake, and the patched copy
  of the Z80 core (interrupts taken at the start of a step, IX/IY reset to 0xffff, both as MAME); `pipeline.py` builds,
  refines and verifies.
- `runtime/` — the board in C: `bt_machine.c` (maps, banks, latches, scanline scheduling, renderer, mixing, hashes,
  states), `bt_mcu.c` (i8751; the native steps and the interpreter share `mcs51_exec`), `bt_ym.cpp` (two ymfm YM2203,
  all four outputs of each).
- `runtime/host/` — the SDL3 runner (GPL-3.0-or-later): `bt_runner.c` (the board's side of the window and the headless
  options), `bt_host.c` (pads, DIP switches, sound, states), and the family's `rh_*` modules. The `rh_*` files are copies of
  taitox2-recomp-fork's `runtime/src/host/` (the master): change them there and copy them here. No PolyForm code in
  the runner (the owner's rule, 2026-12-22).
- `.local/` — ignored: `sdl3` and `ports/Black Tiger/`. `external/` — pinned geolith-libretro and ymfm, never edited.

## Loop

```sh
cd recompiler && python -m blktigerrecomp recompile ../blktiger.zip   # build + refine + verify (about 15 s)
python dragdrop/boot_test.py ".local/ports/Black Tiger"               # headless boot check
UPDATE_RUNNERS.bat                                                    # incremental rebuild after a runtime/ edit
```

The romset is at `C:\agent\references\mame\roms\blktiger.zip`. References come from
`C:\agent\references\mame\mame.exe blktiger -rompath C:\agent\references\mame\roms -video none -sound none
-nothrottle -autoboot_script F.lua`, with `-cfg_directory`, `-nvram_directory` and `-snapshot_directory` pointed outside
that folder; compare with the port's `--headless --frames N --script F --capture DIR --capture-every K` / `--wav F`.
For a coin during play set MAME's "Coin Lockout Hardware Present" to No (FINDINGS). Keep scratch output outside the repo.

## Hard rules

- **Never edit generated C** (`.local/ports/Black Tiger/src`); fix `recompiler/blktigerrecomp/` or `runtime/` and regenerate.
- **Never edit `external/`.**
- Native output must equal the interpreters' (`--reference`, the verify step) before a change is called correct.
- Keep PROGRESS.md (current state, next steps), FINDINGS.md (lessons learned) and KNOWN_ISSUES.md (bugs, as you go) up to date.
- **User verifies end-to-end.** Don't claim "fixed" without their confirmation of the running game.
- **Never commit without explicit user instruction.**
- **No ROMs, dumps, saves, states or logs in the repository.** `blktiger.zip` and `board.pack` are personal. So is a
  built port: never hand one on. The project is GPL-3.0 as a whole; no PolyForm code comes in. Keep `LICENSE`, `licenses/` and `THIRD-PARTY-LICENSES.md`.
