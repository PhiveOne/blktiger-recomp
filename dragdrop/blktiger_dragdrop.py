"""Black Tiger for the drag-and-drop front end: "Recompile Black Tiger ROM.bat" runs this with the files dropped on it. See frontend.py.

License: GPL-3.0-or-later (written for these projects, 2026-12-26).
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / 'recompiler')]

import frontend  # noqa: E402
from blktigerrecomp import __main__ as recompiler, pipeline  # noqa: E402
from blktigerrecomp.common import ConversionError  # noqa: E402


def boot(exe: Path, work: Path, frames: int) -> dict:
    """The port's report after the recompiler's own scripted play (coins, Start, moves)."""
    script = work / 'pads.txt'
    script.write_text(pipeline.route(1, frames), encoding='ascii')
    return pipeline._headless(exe, work, 'start', frames, script)


MACHINE = frontend.Machine(
    drop='blktiger.zip', ports=pipeline.PORTS, exe='BlktigerPort.exe', failure=ConversionError,
    command_line=recompiler.main, recompile=pipeline.recompile, boot=boot, romset='blktiger.zip')

if __name__ == '__main__':
    sys.exit(frontend.main(MACHINE, sys.argv[1:]))
