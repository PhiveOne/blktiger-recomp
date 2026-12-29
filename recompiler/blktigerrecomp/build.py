"""Build a Black Tiger port: adapt the pinned Z80 and ymfm sources, generate the native steps, write the port's game header, board.pack and CMake project.

Adapted from toaplanrecomp's build.py (from capcomcps1recomp's, from RetroRecomp's cps1_build.py, MIT): the Z80 hook,
ymfm's quick-state fixes, the header/pack format and the CMake layout follow it; the board is the Black Tiger model in
runtime/, the host this project's SDL3 runner (runtime/host). Pinned checkouts are only read: every adapted file is
written into the port's src/ folder, and each adaptation checks the exact upstream text it replaces.
"""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path

from .common import RUNTIME, replace_counted, write_if_changed

YMFM_REVISION = '81aec25ccbb98f4873a255f7551ac4dadac59b4a'
YMFM_FILES = ('ymfm.h', 'ymfm_fm.h', 'ymfm_fm.ipp', 'ymfm_opn.h', 'ymfm_opn.cpp', 'ymfm_ssg.h', 'ymfm_ssg.cpp',
              'ymfm_adpcm.h', 'ymfm_adpcm.cpp')
Z80_DISPATCH = '    const uint8_t opcode = nextb(z);\n    cyc += exec_opcode(z, opcode);'
Z80_IM0_DISPATCH = '      cyc += exec_opcode(z, z->irq_data);'
TARGET = 'BlktigerPort'
# The runner (runtime/host/bt_runner.c on the shared rh_* modules; taitox2-recomp-fork, GPL-3.0-or-later)
HOST_SOURCES = ('host/bt_runner.c', 'host/bt_host.c', 'host/rh_runner.c', 'host/rh_vulkan.c', 'host/rh_headless.c', 'host/rh_config.c',
                'host/rh_input_sdl2.c', 'host/rh_menu.cpp', 'host/rh_states.c', 'host/rh_cheats.c', 'host/rh_ui.cpp',
                'host/recomp-common/menu.cpp', 'host/perf_overlay.cpp', 'host/audio_out.c')
BOARD_SOURCES = ('bt_machine.c', 'bt_mcu.c', 'bt_ym.cpp')
PACK_REGIONS = ('board.txt', 'maincpu.bin', 'audiocpu.bin', 'mcu.bin', 'chars.bin', 'tiles.bin', 'sprites.bin')


def sources() -> tuple[Path, Path]:
    from .deps import require
    return require('geolith-libretro'), require('ymfm')


def _write(target: Path, text: str) -> None:
    write_if_changed(target, text.replace('\n', os.linesep).encode('utf-8'))


def _replace_once(text: str, old: str, new: str, what: str) -> str:
    return replace_counted(text, old, new, count=1,
                           error=lambda missing: ValueError(f'Pinned {what} changed; Black Tiger adaptation refused.'))


def ymfm_source(name: str, text: str) -> str:
    """Quick states continue exactly like the saved run (capcomcps1recomp's FM engine fixes, via toaplanrecomp): the engine
    keeps its prepare cadence and channel masks instead of invalidating its caches on load, and each operator rebuilds its
    cache from the restored registers."""
    if name != 'ymfm_fm.ipp':
        return text
    text = _replace_once(text, '\t// invalidate any caches\n\tinvalidate_caches();\n}',
        '\t// Retro-Recomp CPS-1: keep the prepare cadence and channel masks\n'
        '\tstate.save_restore(m_active_channels);\n\tstate.save_restore(m_modified_channels);\n'
        '\tstate.save_restore(m_prepare_count);\n}', 'ymfm engine state')
    return _replace_once(text, '\tstate.save_restore(m_keyon_live);\n}',
        '\tstate.save_restore(m_keyon_live);\n\tif (!state.saving())\n'
        '\t\tm_regs.cache_operator_data(m_choffs, m_opoffs, m_cache);\n}', 'ymfm operator state')


def z80_core(source: str) -> str:
    """The Z80 core with the native step hook: a covered position runs its translated body (opcode bytes checked),
    anything else falls back to the interpreter and is counted. toaplanrecomp's patch with the Black Tiger names."""
    from .z80_aot import adapt_source
    source = adapt_source(source)
    source = _replace_once(source, Z80_DISPATCH, '''    if(!rr_bt_z80_try(z,&cyc)) {
        rr_bt_z80_note_fallback(BT_CPU_OF(z),z->pc);
        const uint8_t opcode=nextb(z);cyc+=exec_opcode(z,opcode);
    }''', 'Z80 dispatch')
    source = _replace_once(source, Z80_IM0_DISPATCH,
        '      ++rr_bt_interpreted_z80[BT_CPU_OF(z)];\n' + Z80_IM0_DISPATCH, 'Z80 IM 0 dispatch')
    source = _replace_once(source, 'static unsigned exec_opcode(z80* const z, uint8_t opcode);',
        '#include "bt_native.h"\nstatic int rr_bt_z80_try(z80*,unsigned*);\n'
        'static unsigned exec_opcode(z80* const z, uint8_t opcode);', 'Z80 declarations')
    # MAME takes a pending interrupt before the next instruction; the pinned core ran one more first.
    source = _replace_once(source, '''static unsigned z80_step_s(z80* const z) {
  unsigned cyc = 0;
''', '''static unsigned z80_step_s(z80* const z) {
  unsigned cyc = process_interrupts(z);
  if (cyc) return cyc;
''', 'Z80 step start')
    source = _replace_once(source, '''  cyc += process_interrupts(z);
  return cyc;
}''', '''  return cyc;
}''', 'Z80 step end')
    helpers = '''#include "bt_z80_steps.inc"
static int rr_bt_z80_try(z80 *z,unsigned *cycles) {
    if(rr_bt_force_reference)return 0;
    const int cpu=BT_CPU_OF(z);uint32_t offset;const RrBtZ80Step *op=NULL;
    if(rr_bt_z80_code_location(cpu,z->pc,&offset))op=rr_bt_z80_native_lookup(cpu,offset);
    if(!op)return 0;
    for(unsigned n=0;n<4;++n)if(op->mask&(1u<<n)) {
        uint8_t actual;if(!rr_bt_z80_code_byte(cpu,(uint16_t)(z->pc+n),&actual) || actual!=op->bytes[n])return 0;
    }
    ++rr_bt_native_z80[cpu];*cycles=op->execute(z);return 1;
}
#undef GET_BIT'''
    return _replace_once(source, '#undef GET_BIT', helpers, 'Z80 helpers end')


def engine(src: Path) -> str:
    """The port's engine sources; returns the adapted (unhooked) Z80 text the step generator reads."""
    from .z80_aot import adapt_source
    geolith, ymfm = sources()
    for name in YMFM_FILES:
        _write(src / 'engine/ymfm' / name, ymfm_source(name, (ymfm / 'src' / name).read_text(encoding='utf-8')))
    _write(src / 'engine/miniz/miniz.c', (geolith / 'deps/miniz/miniz.c').read_text(encoding='utf-8'))
    _write(src / 'engine/miniz/miniz.h', (geolith / 'deps/miniz/miniz.h').read_text(encoding='utf-8'))
    _write(src / 'engine/z80/z80.h', (geolith / 'src/z80/z80.h').read_text(encoding='utf-8'))
    z80_text = (geolith / 'src/z80/z80.c').read_text(encoding='utf-8')
    _write(src / 'engine/z80/z80.c', z80_core(z80_text))
    return adapt_source(z80_text)


def cmake_project(name: str = TARGET) -> str:
    rt = RUNTIME.as_posix()
    return f'''cmake_minimum_required(VERSION 3.20)
project({name} LANGUAGES C CXX)
# Generated by blktigerrecomp (recompiler/blktigerrecomp/build.py). Never edit: run the recompiler again to regenerate.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${{CMAKE_BINARY_DIR}}/Release")
set(RT "{rt}")
add_library(bt_native STATIC
  {" ".join("${RT}/" + n for n in BOARD_SOURCES)}
  bt_mcu_steps.c engine/ymfm/ymfm_opn.cpp engine/ymfm/ymfm_ssg.cpp engine/ymfm/ymfm_adpcm.cpp engine/z80/z80.c)
target_include_directories(bt_native PUBLIC . engine/z80 engine/ymfm "${{RT}}")
target_compile_options(bt_native PRIVATE -w)

set(SDL3_DIR "${{BT_SDL3_ROOT}}/lib/cmake/SDL3" CACHE PATH "" FORCE)
find_package(SDL3 REQUIRED CONFIG NO_DEFAULT_PATH PATHS "${{SDL3_DIR}}")
add_executable({name} {" ".join("${RT}/" + n for n in HOST_SOURCES)} engine/miniz/miniz.c)
target_include_directories({name} PRIVATE . "${{RT}}/host" engine/miniz)
target_compile_definitions({name} PRIVATE SDL_MAIN_HANDLED)
target_link_libraries({name} PRIVATE bt_native SDL3::SDL3)
if(WIN32)
  target_link_libraries({name} PRIVATE shell32 winmm)
  target_link_options({name} PRIVATE -static-libgcc -static-libstdc++)
endif()
'''


def dip_table() -> tuple[int, str]:
    """(count, C initializer of the BtDip rows): bank, mask, factory value, name, settings, no condition."""
    from .romset import DIPS
    rows = []
    for bank, mask, default, name, settings in DIPS:
        rows.append('{%d,%d,%d,%s,%d,{%s},{%s},-1,0,0,0}' % (
            bank, mask, default, json.dumps(name), len(settings),
            ','.join(str(value) for value, _ in settings), ','.join(json.dumps(label) for _, label in settings)))
    return len(rows), ','.join(rows)


def pack(board: Path) -> bytes:
    """The board folder as one file: "BTZ1", size, zlib("BTIGPACK" table + regions) (bt_main.c unpack)."""
    import zlib
    entries = [(name, (board / name).read_bytes()) for name in PACK_REGIONS]
    raw = b'BTIGPACK' + len(entries).to_bytes(4, 'little')
    raw += b''.join(name.encode('ascii').ljust(16, b'\0') + len(data).to_bytes(4, 'little') for name, data in entries)
    raw += b''.join(data for _, data in entries)
    return b'BTZ1' + len(raw).to_bytes(4, 'little') + zlib.compress(raw, 9)


def state_key(game_set, src: Path) -> str:
    """Save states load only into the same romset, board model and YM2203 engine.

    The native code is left out on purpose: a state holds only board state (CPUs, RAM, chips), which is the same whether
    the code ran native or on the interpreters, so a refine pass that translates more code keeps the player's states."""
    key = hashlib.sha256(b'BLKTIGERRECOMP-state-v1:' + YMFM_REVISION.encode() + game_set.sha256.encode())
    for path in sorted(RUNTIME.glob('*.[ch]')) + sorted(RUNTIME.glob('*.cpp')) + sorted(RUNTIME.glob('*.inc')):
        key.update(path.name.encode()); key.update(path.read_bytes())
    return key.hexdigest()[:32]


def prepare(src: Path, game_set, *, title: str, observations: dict | None = None) -> dict:
    """Write a Black Tiger port's sources: board regions, engines, interpreters, native steps, the game header,
    board.pack and the CMake project."""
    from . import codegen, romset
    from .common import atomic_json
    board = src / 'board'
    regions = romset.write_board(board, game_set)
    z80_source = engine(src)
    analysis = codegen.generate(src, regions, z80_source, observations)
    atomic_json(src / 'native-analysis.json', analysis)
    table = ','.join('{%d,%d,%d,%d}' % row for row in romset.INPUTS)
    dip_count, dip_rows = dip_table()
    _write(src / 'bt_game.h', '#pragma once\n#define BT_TITLE ' + json.dumps(title) +
           '\n#define BT_SET ' + json.dumps(romset.SET) +
           f'\n#define BT_ROTATION {romset.ROTATION}\n#define BT_PLAYERS 2'
           f'\n#define BT_INPUT_TABLE {table}\n#define BT_DIP_COUNT {dip_count}'
           f'\n#define BT_DIP_TABLE {dip_rows}'
           f'\n#define BT_DSW1_DEFAULT {romset.FACTORY[0]}\n#define BT_DSW2_DEFAULT {romset.FACTORY[1]}'
           f'\n#define BT_DSW3_DEFAULT {romset.FACTORY[2]}'
           '\n#define BT_HISCORE ' + ','.join('{0x%x,0x%x,0x%02x,0x%02x,-1}' % row for row in romset.HISCORE) +
           f'\n#define BT_STATE_KEY {json.dumps(state_key(game_set, src))}\n')
    _write(src / 'CMakeLists.txt', cmake_project(TARGET))
    payload = pack(board)
    write_if_changed(src / 'board.pack', payload)
    return {'set': romset.SET, 'analysis': analysis, 'packed_sha256': hashlib.sha256(payload).hexdigest()}
