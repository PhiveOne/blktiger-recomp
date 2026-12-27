"""Small shared helpers for the Black Tiger recompiler (copied from toaplanrecomp).

RetroRecomp spreads these over core.py, paths.py, library.py, conversion_common.py, gun16_runtime.py and
megadrive_codegen.py; this project needs only the few functions below, with the same behaviour.
Original RetroRecomp code: MIT (licenses/RetroRecomp-LICENSE.txt).
"""
from __future__ import annotations

import json
import os
import subprocess
import tempfile
from pathlib import Path
from typing import Callable

# Repository root: <root>/recompiler/blktigerrecomp/common.py
ROOT = Path(__file__).resolve().parents[2]
ASSETS = ROOT / 'assets'   # RetroRecomp's resource names start with 'assets/'; see capcom_catalogue
EXTERNAL = ROOT / 'external'
RUNTIME = ROOT / 'runtime'


class ConversionError(RuntimeError):
    """A conversion step that cannot go on; the message says why."""


def run(command, *, cwd=None, log: Path | None = None, timeout: float | None = None, env=None) -> str:
    """Run a command; return its standard output. A non-zero exit raises ConversionError (the log keeps the output)."""
    command = [str(part) for part in command]
    result = subprocess.run(command, cwd=cwd, capture_output=True, text=True, errors='replace', timeout=timeout, env=env)
    if log is not None:
        log = Path(log)
        log.parent.mkdir(parents=True, exist_ok=True)
        with log.open('a', encoding='utf-8', errors='replace') as stream:
            stream.write('$ ' + ' '.join(command) + '\n' + result.stdout + result.stderr + '\n')
    if result.returncode:
        tail = (result.stdout + result.stderr).strip().splitlines()[-25:]
        raise ConversionError(f'{Path(command[0]).name} failed (exit {result.returncode})' +
                              (f'; see {log}' if log else '') + ('\n' + '\n'.join(tail) if tail else ''))
    return result.stdout


def atomic_json(path: Path, value) -> None:
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    handle, temporary = tempfile.mkstemp(dir=path.parent, prefix=path.name + '.', suffix='.tmp')
    with os.fdopen(handle, 'w', encoding='utf-8') as stream:
        json.dump(value, stream, indent=2)
    os.replace(temporary, path)


def write_changed(path: Path, source: str) -> None:
    """Write text unless the file already holds it (an unchanged file keeps its timestamp: nothing recompiles)."""
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.is_file() or path.read_text(encoding='utf-8') != source:
        path.write_text(source, encoding='utf-8', newline='\n')


def write_if_changed(path: Path, data: bytes) -> bool:
    path = Path(path)
    if path.is_file() and path.read_bytes() == data:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return True


def replace_counted(source: str, old: str, new: str, *, count: int | None = 1,
                    error: Callable[[str], Exception]) -> str:
    """Replace `old` when it occurs exactly `count` times (`None`: at least once); otherwise raise `error(old)`.

    A pinned upstream whose text moved is never patched blindly."""
    found = source.count(old)
    if (not found) if count is None else (found != count):
        raise error(old)
    return source.replace(old, new)


def strict_replace(source: str, old: str, new: str) -> str:
    """RetroRecomp's gun16_runtime.replace: exactly one occurrence, or refuse."""
    if source.count(old) != 1:
        raise ConversionError('Pinned upstream text changed; refusing an ambiguous patch: ' + old[:65])
    return source.replace(old, new, 1)


def selected_bios_path(value) -> Path | None:
    if not isinstance(value, (str, Path)) or not str(value).strip():
        return None
    return Path(value).expanduser().resolve()
