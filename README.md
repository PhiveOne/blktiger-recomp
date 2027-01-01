# blktiger-recomp — Capcom Black Tiger static recompiler

Turns the MAME romset of **Black Tiger** (Capcom, 1987; set `blktiger`) into a native Windows program: the programs of
its three processors are translated ahead of time into C, compiled with MinGW, and run on a C model of the board. It has
drag-and-drop recompiling, an Esc menu, `settings.ini`, DIP switches, cheats, save states and rewind, and builds with
CMake, Ninja, MinGW-w64 GCC and SDL3.

## Screenshots

The title screen, as the port shows it.

<table>
  <tr>
    <td align="center"><a href="docs/Game-Black-Tiger.md"><img src="docs/images/blktiger.jpg" width="280" alt="Black Tiger"></a><br><sub>Black Tiger</sub></td>
  </tr>
</table>

## Games

| Game | Windows | |
|---|---|---|
| Black Tiger | ✅ | [page](docs/Game-Black-Tiger.md) |

✅ played on Windows.

## The board

The board: a 6 MHz **Z80** main CPU with 16 ROM banks, a 3.58 MHz **Z80** sound CPU with two **YM2203**, an 8 MHz
**i8751** protection MCU; a scrolling background in two shapes (8x4 or 4x8 screens), 128 sprites and a text layer;
256x224, horizontal, 59.64 Hz. The model is adapted from MAME's Black Tiger driver (`licenses/mame-blktiger.md`).

- **How it runs:** both Z80 programs are translated at every byte position (positions with the same instruction share
  one C body), and the MCU program by traversal, so no code of the romset is left to an interpreter on the tested
  routes. A verify pass checks that the native port and the interpreters (`--reference`) give identical CPU, RAM,
  picture and sound over the same scripted route.

## Requirements (Windows)

- **Python 3.12+** on PATH.
- **MinGW-w64 GCC** (e.g. WinLibs UCRT), **Ninja** and **CMake 3.20+**, all on PATH.
- **SDL3 3.4.20 for MinGW** at `.local/sdl3` (a shared build: `bin/SDL3.dll`, `lib/libSDL3.dll.a`,
  `lib/cmake/SDL3`), or set `BT_SDL3_ROOT`. Build it from the `SDL3-3.4.20.tar.gz` source with
  `cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF`, then
  `cmake --install <build> --prefix .local/sdl3`.
- **git** — the first run fetches the pinned geolith-libretro (Z80 core, miniz) and ymfm into `external/`;
  `python -m blktigerrecomp deps` does it on its own.

## Recompiling

**Drag and drop:** drag `blktiger.zip` onto `dragdrop/Recompile Black Tiger ROM.bat`. The port appears in
`.local/ports/Black Tiger/`; double-click its `Play.bat`.

**Command line** (from `recompiler/`):

```powershell
python -m blktigerrecomp recompile ..\blktiger.zip
python -m blktigerrecomp identify ..\blktiger.zip
python ..\dragdrop\boot_test.py "..\.local\ports\Black Tiger"
```

**After editing `runtime\`**, `UPDATE_RUNNERS.bat` recompiles every built port in `.local\ports` incrementally, without
regenerating its code (close the game first; `UPDATE_RUNNERS.bat nopause` for scripts). A change to `recompiler\` needs a
recompile instead.

Options: `--title`, `--out`, `--passes N` (refine passes, default 3), `--frames N` (frames per refine run, default
7200), `--no-verify`, `--state FILE` (a save state such as `states/blktiger_1.state` to refine and verify from as well;
repeatable).

## Playing

| | Player 1 | Player 2 | Controller |
|---|---|---|---|
| Move | Arrow keys | Keypad 8/2/4/6 | D-pad, left stick |
| Attack, jump | S, D | Keypad 7, 9 | A, B |
| Start | Enter | Keypad Enter | Start |
| Coin | 5 | 6 | Back |

**State slot:** *System > State slot* (1-9) is the slot that *Save state* / *Load state*, their bindable keys and the
controller's save and load buttons (LB, hold RB) use. The state browser (F7, Back+RB) opens on it, and moving its
cursor selects that slot. It is kept in `settings.ini` (`[controller.states] slot`). Shift+F1..F9 / hold F1..F9 still
save and load their own numbered slot.

### Hotkeys

| Key | What it does |
|---|---|
| Esc | Opens the menu |
| Shift+F1..F9 | Saves a state to that slot |
| Hold F1..F9 | Loads the state from that slot (slots 7 and 8: hold Ctrl+F7 / Ctrl+F8) |
| F7 | State browser |
| F8 | Rewind (off until it is switched on in the States page) |
| F10 | Performance overlay ([what it shows](docs/OVERLAY.md)); Ctrl+arrows move it to another corner |
| F11 | Fullscreen |
| F12 | Saves the picture as the port's title screen |

### The Esc menu

- **Display:** includes *Rotate*, which turns the picture, the menus and the messages together for a monitor on its side.
- **Graphics:** the shader and its settings (see below).
- **Audio**, **States**, **Cheats** and **Controls**.
- **Game options:** the DIP switches: coinage, flip screen, test mode, lives, difficulty, demo sounds, continue, cabinet and freeze, with MAME's names. Most are read at power-on, so use *Reset game* after changing them.

### Shaders

The shader is off by default (`[video] shader = 0`).

- **Shader:** Off, Sharp, CRT, Smooth, LCD, Monochrome, CRT with mask.
- **Shader settings:** scanlines, mask, grid, vignette, brightness, saturation, softness, persistence.
- It is pcenginerecomp's display shader, `runtime/host/shaders/display.hlsl`.

### Graphics driver

- **Shader off:** the picture goes through SDL3's renderer: Vulkan first, Direct3D 12 next, SDL's own pick last.
- **Shader on:** it goes through SDL's GPU renderer, on a Vulkan or else a Direct3D 12 device. Without either, the picture
  is plain and a notice says so.
- The performance overlay's GPU row shows which one is in use.
- **To try another renderer**, start the port with a switch: `Play.bat --vulkan`, `--d3d` (Direct3D 12), `--d3d11` or
  `--opengl`. It holds for that run only. If that one cannot start, the usual order follows. The shader stays off with
  `--d3d11` and `--opengl`.

### Good to know

- The game itself draws the "1UP" row against the top edge of the picture, with its first line cut. MAME shows the same.
- The hotkeys, the menu and the frame pacing are in the runner: `runtime/host/bt_runner.c` on the `rh_*` modules beside it.

### Files beside the game

In `.local/ports/Black Tiger/b/Release/`: `BlktigerPort.exe`, `board.pack` (your romset's
regions), `SDL3.dll`; once played, `settings.ini` (`[dips]` holds DSWA-DSWC), `saves/blktiger.hi` (the ranking, which
the board itself forgets at power-off), `cheats/` (RAM codes `AAAA:VV` for $E000-$FFFF; ROM patches are refused because
the ROM runs as native code) and `states/`.

## Layout

```text
recompiler/blktigerrecomp/  romset reader and tables (romset.py), step generator (codegen.py, z80_aot.py), build and
                            refine/verify pipeline
runtime/                    the board model (bt_machine.c), the i8751 (bt_mcu.c), the YM2203 pair (bt_ym.cpp)
runtime/host/               SDL3 runner, Esc menu, settings.ini, cheats, input map, states and rewind
dragdrop/                   Recompile Black Tiger ROM.bat, blktiger_dragdrop.py, frontend.py, boot_test.py
tools/update_runners.py     UPDATE_RUNNERS.bat: the port built again on the current runner
docs/                       a page for each game, OVERLAY.md (the performance overlay)
licenses/, THIRD-PARTY-LICENSES.md
PROGRESS.md                 current state and next steps
FINDINGS.md                 lessons learned
KNOWN_ISSUES.md             open issues, for hand-off
```

## License

GPL-3.0 as a whole (`LICENSE`). It holds MIT and BSD-3-Clause parts (MAME, ymfm) that keep their own notices: see
`THIRD-PARTY-LICENSES.md`. No ROMs are included or downloaded; a built port contains your romset, is for your own use and
must not be handed on.
