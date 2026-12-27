# MAME: Black Tiger driver and MCS-51 core

The Black Tiger board model (`runtime/bt_machine.c`, `runtime/bt_machine.h`) adapts to C the board logic of MAME's
Black Tiger driver: the memory and I/O maps, ROM and scroll RAM banking, the latches between the three processors, input
ports and DIP switches, the interrupt wiring, the background, sprite and text layers with their priorities, the palette
and the speaker mix. The i8751 model (`runtime/bt_mcu.c`) follows the instruction semantics of MAME's MCS-51 core. The
ROM, input and DIP tables in `recompiler/blktigerrecomp/romset.py` come from the driver. All these MAME files are
`license:BSD-3-Clause`:

- `src/mame/capcom/blktiger.cpp` — `copyright-holders:Paul Leaman`
- `src/devices/cpu/mcs51/` — `copyright-holders:MagikalUnicorn; Steve Ellenoff; Steve Ellenoff, Manuel Abadia, Couriersud`
- `src/devices/sound/ymopn.cpp` (the YM2203's fidelity and output routing) — `copyright-holders:Aaron Giles`
- `src/emu/drawgfx.cpp` (`copyright-holders:Nicola Salmoria, Aaron Giles`) and `src/emu/tilemap.cpp`
  (`copyright-holders:Aaron Giles`): the pixel and priority rules the renderer reproduces

The native code the recompiler writes is generated on the user's machine from the user's own ROMs and is never
distributed. The YM2203 is ymfm (see `licenses/ymfm.md`); the Z80 is the pinned Geolith copy of superzazu/z80 (see
`licenses/superzazu-z80.md`).

## BSD-3-Clause

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
   disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following
   disclaimer in the documentation and/or other materials provided with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
