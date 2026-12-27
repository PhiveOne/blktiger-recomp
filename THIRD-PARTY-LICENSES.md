# Third-party components and licenses

This project combines code from several sources. Each keeps its own license; the full texts and notices are in
`licenses/`. No PolyForm code is left in the current files. The project as a whole is under the GNU General Public License,
version 3 (the shared menu is GPL-3.0-only); the MIT, BSD, zlib and other parts keep their own notices.
Its text is in `LICENSE`. A built port holds the
player's own romset and is never handed on.

| Component | Where | License | Notice |
|---|---|---|---|
| **RetroRecomp 1.12.1** converter structure, build flow, Z80 AOT and host glue (via capcomcps1recomp, toaplanrecomp and ajax-recomp) | `recompiler/blktigerrecomp/` (`common.py`, `toolchain.py`, `z80_aot.py`, the build/pipeline flow), `runtime/host/bt_host.c` | MIT | `licenses/RetroRecomp-LICENSE.txt` |
| **MAME Black Tiger driver** and MCS-51 core (board logic, renderer rules and instruction semantics adapted; ROM/input/DIP tables) | `runtime/bt_machine.*`, `runtime/bt_mcu.*`, `recompiler/blktigerrecomp/romset.py` | BSD-3-Clause | `licenses/mame-blktiger.md` |
| **The recomp family's runner** (`rh_*`, written for taitox2-recomp-fork and nesrecomp) and this port's program around it: the Esc menu's pages, settings.ini, input, the save state browser and rewind, cheats, the corner messages, the window, loop and pacing; the headless runs (whose command line and report keep the older runner's) | `runtime/host/bt_runner.c`, `runtime/host/rh_*` | GPL-3.0-or-later | `LICENSE`, `runtime/host/rh_runner.h` |
| **The recomp family's drag-and-drop front end**, written new for these projects on 2026-12-26 | `dragdrop/` | GPL-3.0-or-later | the headers of its files |
| **pcenginerecomp's display shader** (`display.hlsl`, its compiled SPIR-V/DXIL, the shader page's settings and the Softness/Persistence effects, written again in C) | `runtime/host/shaders/display.hlsl`, `runtime/host/rh_display_shader.h`, `tools/build_display_shader.py`, parts of `rh_runner.c` | MIT (Copyright (c) 2026 Carl Prewitt Jr. and PC Engine Recomp contributors) | `licenses/pcenginerecomp-MIT.md` |
| **font8x8** (Daniel Hepper, after Marcel Sondaar's IBM-PC font): the runner's 8x8 capitals | `runtime/host/rh_font8.h` (generated from it) | public domain | <https://github.com/dhepper/font8x8> |
| **recomp-common** in-game menu, with a local change (`MenuColors`, `barHeight`) (copied from cps2recomp 2.4.0, recomp-common commit 4c08ee3) and its arcade pages | `runtime/host/recomp-common/` | GPL-3.0-only (Tommy McLeroy) | `LICENSE`, `runtime/host/recomp-common/README.md` |
| **Super3D 0.7.0** metrics panel (ported to a software-drawn overlay) | `runtime/host/perf_overlay.*` | MIT (Copyright (c) 2026 vfjoo888) | the notice in `runtime/host/perf_overlay.cpp` |
| **MAME's hiscore plugin** (the method) | `runtime/host/ram_scores.h` | CC0 | in the file; the rows, from its `hiscore.dat`, in `romset.py` |
| **Z80 core** (superzazu/z80), via geolith-libretro (pinned, fetched; the build patches its own copy) | `external/geolith-libretro/src/z80` | MIT | `licenses/superzazu-z80.md` |
| **miniz**, via geolith-libretro (pinned, fetched) | `external/geolith-libretro/deps/miniz` | MIT | in the fetched source |
| **ymfm** YM2203 (pinned, fetched) | `external/ymfm` | BSD-3-Clause | `licenses/ymfm.md` |
| **SDL3 3.4.20** | `.local/sdl3`, `SDL3.dll` beside each port | zlib | `licenses/SDL3.md` |
| **GCC runtime libraries** (`libgcc_s_seh-1.dll`, `libstdc++-6.dll`) | beside each port | GPL-3.0 with GCC Runtime Library Exception 3.1 | <https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html> |
| **MinGW-w64 winpthreads** (`libwinpthread-1.dll`) | beside each port | MIT AND BSD-3-Clause-Clear | <https://www.mingw-w64.org/> |

No ROM, dump, save or state is part of this project. A built port's `board.pack` holds the romset it was
built from: it is the player's own and is never distributed.

The older drag-and-drop front end (PolyForm Noncommercial 1.0.0, <https://polyformproject.org/licenses/noncommercial/1.0.0>)
was replaced on 2026-12-26 by the GPL one above.
