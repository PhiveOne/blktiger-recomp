"""The drag-and-drop front end of the C:\\agent recompilers. This file is the same in every project that has it.

A project's own `<name>_dragdrop.py` describes its machine (Machine, below) and hands over the command line:

    <name>_dragdrop.py <dropped file> ...        make a port from each, then start each once without a window
    <name>_dragdrop.py recompile <file> ...      the recompiler's own command line, unchanged (also identify, deps, list)

and its `boot_test.py` checks a port that is already built. One file that fails does not stop the others.

License: GPL-3.0-or-later (written for these projects, 2026-12-26).
"""
from __future__ import annotations

import glob
import os
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Callable
from zipfile import BadZipFile

COMMANDS = ('recompile', 'identify', 'deps', 'list', '-h', '--help')
# Where the tools are when they were installed but this console's PATH does not have them (yet).
TOOL_PLACES = {
    'gcc': ('C:/mingw64/bin', 'C:/winlibs/mingw64/bin', '{local}/mingw64/bin',
            '{local}/Microsoft/WinGet/Packages/BrechtSanders.WinLibs*/mingw64/bin'),
    'ninja': ('{local}/Microsoft/WinGet/Packages/Ninja-build.Ninja*', '{local}/Microsoft/WinGet/Links'),
    'cmake': ('C:/Program Files/CMake/bin',),
}


@dataclass(frozen=True)
class Machine:
    drop: str                             # what to drop: 'a CPS-1 romset ZIP'
    ports: Path                           # the folder the ports are made in
    exe: str                              # the game's program in b/Release
    failure: type[Exception]              # the recompiler's own error
    command_line: Callable                # the recompiler's main(argv)
    recompile: Callable                   # recompile(file) -> the port's folder
    boot: Callable                        # boot(exe, work folder, frames) -> the port's report
    frames: int = 1800                    # how long the start check plays
    romset: str = ''                      # a one-game project: the ZIP looked for in a dropped folder
    checks_itself: bool = False           # recompile() already ends with a start check


def find_tools() -> None:
    local = os.environ.get('LOCALAPPDATA', '')
    for tool, places in TOOL_PLACES.items():
        if shutil.which(tool):
            continue
        found = [exe for place in places for exe in glob.glob(f'{place.format(local=local)}/{tool}.exe')]
        if found:
            os.environ['PATH'] += os.pathsep + str(Path(found[0]).parent)


def running(machine: Machine) -> list[str]:
    """The ports being played: Windows lets nobody write to a running program's file."""
    names = []
    for exe in machine.ports.glob(f'*/b/Release/{machine.exe}'):
        try:
            exe.open('r+b').close()
        except OSError:
            names.append(exe.parents[2].name)
    return names


def reason(machine: Machine, problem: Exception) -> str:
    if isinstance(problem, BadZipFile):
        text = 'this is not a ZIP file'
    else:
        text = str(problem) or type(problem).__name__
    playing = running(machine)
    if playing and ('Permission denied' in text or isinstance(problem, PermissionError)):
        text = f'the game is running. Close it and drop the file again. (Running now: {", ".join(playing)})'
    return text


def start_check(machine: Machine, port: Path, frames: int) -> tuple[bool, str]:
    """Play a built port without a window: does it run to the end, show a picture and make a sound?"""
    exe = port.resolve() / 'b' / 'Release' / machine.exe
    if not exe.is_file():
        raise machine.failure(f'there is no {machine.exe} in {exe.parent}')
    with tempfile.TemporaryDirectory(prefix='start-check-') as work:
        report = machine.boot(exe, Path(work), frames)
    picture, sound = report['nonuniform_frames'], report['nonzero_samples']
    missing = [name for name, amount in (('picture', picture), ('sound', sound)) if not amount]
    if missing:
        return False, f'It ran {frames} frames, but with no {" and no ".join(missing)}.'
    return True, f'It runs: {frames} frames, with a picture in {picture} of them, and sound.'


def make_port(machine: Machine, item: Path) -> None:
    if item.is_dir():
        if not machine.romset or not (item / machine.romset).is_file():
            raise machine.failure(f'this is a folder; drop {machine.drop}' + (f' or a folder holding {machine.romset}' if machine.romset else ''))
        item /= machine.romset
    if not item.is_file():
        raise machine.failure('there is no such file')
    port = Path(machine.recompile(item))
    if not machine.checks_itself:
        print('Starting it once without a window ...')
        works, words = start_check(machine, port, machine.frames)
        print(f'  {words}' + ('' if works else ' The port was kept: see for yourself in the window.'))
    print(f'Ready to play: {port / "Play.bat"}')


def main(machine: Machine, arguments: list[str]) -> int:
    sys.stdout.reconfigure(line_buffering=True, errors='replace')
    find_tools()
    if arguments and arguments[0] in COMMANDS:
        return machine.command_line(arguments)
    if not arguments:
        print(f'Drop {machine.drop} on the .bat file in this folder (several at once work too).')
        return 2
    failed = []
    for number, item in enumerate(map(Path, arguments), 1):
        print(f'[{number}/{len(arguments)}] {item.name}')
        try:
            make_port(machine, item)
        except (machine.failure, BadZipFile, ValueError, OSError, subprocess.SubprocessError) as problem:
            failed.append(item.name)
            print(f'NOT DONE: {reason(machine, problem)}')
        print()
    if failed and len(arguments) > 1:
        print(f'{len(arguments) - len(failed)} of {len(arguments)} done. Not done: {", ".join(failed)}')
    return 1 if failed else 0


def boot_main(machine: Machine, arguments: list[str]) -> int:
    if not 1 <= len(arguments) <= 2 or not all(a.isdigit() for a in arguments[1:]):
        print('usage: python dragdrop/boot_test.py "<port folder>" [frames]')
        return 2
    try:
        works, words = start_check(machine, Path(arguments[0]), int(arguments[1]) if arguments[1:] else machine.frames)
    except (machine.failure, ValueError, OSError, subprocess.SubprocessError) as problem:
        works, words = False, str(problem)
    print(('OK. ' if works else 'FAILED. ') + words)
    return 0 if works else 1
