"""The Windows toolchain: CMake, Ninja, MinGW-w64 GCC/G++ and SDL3 3.4.20 for MinGW.

SDL3's MinGW prefix (include/, lib/, bin/SDL3.dll) is searched in $BT_SDL3_ROOT, then .local/sdl3 in this
checkout, then the compiler's own prefix. Visual Studio is not used.
"""
from __future__ import annotations

import os
import shutil
from pathlib import Path

from .common import ROOT, ConversionError, run

GENERATOR = 'Ninja'
BUILD_JOBS = str(max(2, min(os.cpu_count() or 2, 16)))
EXE = '.exe' if os.name == 'nt' else ''


def check_tools() -> None:
    missing = [tool for tool in ('cmake', 'ninja', 'gcc', 'g++') if not shutil.which(tool)]
    if missing:
        raise ConversionError(', '.join(missing) + ' not found on PATH. This project builds with CMake, Ninja and '
                              'MinGW-w64 GCC (for example: winget install BrechtSanders.WinLibs.POSIX.UCRT).')


def sdl3_root() -> Path | None:
    value = os.environ.get('BT_SDL3_ROOT')
    if value and (Path(value) / 'lib/cmake/SDL3').is_dir():
        return Path(value)
    local = ROOT / '.local' / 'sdl3'
    if (local / 'lib' / 'libSDL3.dll.a').is_file():
        return local
    gcc = shutil.which('gcc')
    if gcc:
        prefix = Path(gcc).resolve().parent.parent
        for candidate in (prefix, prefix / 'x86_64-w64-mingw32'):
            if (candidate / 'lib/cmake/SDL3').is_dir():
                return candidate
    return None


def cmake_configure(source: Path, build: Path, *, log: Path, sdl: bool = False) -> None:
    check_tools()
    command = ['cmake', '-S', source, '-B', build, '-G', GENERATOR, '-DCMAKE_BUILD_TYPE=Release',
               '-DCMAKE_C_COMPILER=gcc', '-DCMAKE_CXX_COMPILER=g++']
    if sdl:
        root = sdl3_root()
        if root is None:
            raise ConversionError('SDL3 for MinGW was not found. Build SDL3 3.4.20 from the source tarball into '
                                  '.local/sdl3 (or set BT_SDL3_ROOT); see README.md.')
        command.append('-DBT_SDL3_ROOT=' + root.as_posix())
    run(command, log=log, timeout=600)


def cmake_build(build: Path, target: str, *, log: Path) -> None:
    run(['cmake', '--build', build, '--config', 'Release', '--target', target, '--parallel', BUILD_JOBS],
        log=log, timeout=3600)


def executable(build: Path, target: str) -> Path:
    return Path(build) / (target + EXE)


def runtime_dlls() -> list[Path]:
    """DLLs a MinGW build needs beside it: SDL3.dll and the GCC runtime (from the SDL prefix's bin, else the compiler's)."""
    found = []
    root = sdl3_root()
    gcc_bin = Path(shutil.which('gcc') or '.').resolve().parent
    for name in ('SDL3.dll', 'libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll'):
        for folder in ([root / 'bin'] if root else []) + [gcc_bin]:
            if (folder / name).is_file():
                found.append(folder / name)
                break
    return found
