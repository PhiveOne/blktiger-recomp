"""Builds the ports again with the current runner, keeping each port's settings, states, saves and cheats.

    python tools/update_runners.py                      every port in .local/ports
    python tools/update_runners.py "<port folder>" ...  only those

After a change to runtime/host (the runner) or the runtime, a port is rebuilt from the C it already has: its
src/CMakeLists.txt is written again by the generator (recompiler/blktigerrecomp/build.py, so a new list of runner sources is picked
up), then CMake and Ninja build b/Release/BlktigerPort.exe. The romset is not recompiled, so this is quick. A runtime change
that alters the board's state still makes older save states unusable at the next recompile (the state key).

License: GPL-3.0-or-later (written for the recomp family's runner, 2026-12-22).
"""
from __future__ import annotations

import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'recompiler'))

from blktigerrecomp import toolchain  # noqa: E402
from blktigerrecomp.build import TARGET, cmake_project  # noqa: E402
from blktigerrecomp.common import ConversionError  # noqa: E402
from blktigerrecomp.pipeline import _copy_runtime  # noqa: E402

PORTS = ROOT / '.local' / 'ports'


def rebuild(port: Path) -> None:
    src, build, logs = port / 'src', port / 'b', port / 'logs'
    if not (src / 'CMakeLists.txt').is_file():
        raise ConversionError(f'{port.name}: no generated sources; drop the romset again to recompile it')
    logs.mkdir(exist_ok=True)
    text = cmake_project(TARGET)
    if (src / 'CMakeLists.txt').read_text(encoding='utf-8') != text:
        (src / 'CMakeLists.txt').write_text(text, encoding='utf-8', newline='\n')
    started = time.perf_counter()
    toolchain.cmake_configure(src, build, log=logs / 'configure-update.log', sdl=True)
    toolchain.cmake_build(build, TARGET, log=logs / 'build-update.log')
    _copy_runtime(build / 'Release', src, print)
    print(f'  {port.name}: built in {time.perf_counter() - started:.0f} s')


def main(argv: list[str]) -> int:
    ports = [Path(a).resolve() for a in argv] or sorted(p for p in PORTS.iterdir() if (p / 'src').is_dir())
    if not ports:
        print(f'No ports in {PORTS}')
        return 1
    toolchain.check_tools()
    failed = []
    for n, port in enumerate(ports, 1):
        print(f'[{n}/{len(ports)}] {port.name}')
        try:
            rebuild(port)
        except Exception as error:  # (a port that fails does not stop the others)
            print(f'  FAILED: {error}')
            failed.append(port.name)
    print(f'{len(ports) - len(failed)} of {len(ports)} ports built' + (': failed ' + ', '.join(failed) if failed else '.'))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
