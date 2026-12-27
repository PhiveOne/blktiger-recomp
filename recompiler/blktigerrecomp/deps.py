"""Pinned upstream sources, cloned into external/ and only read (the same pins as toaplanrecomp).

geolith-libretro gives the Z80 core (its text is adapted at generation time with strict replacements), ymfm the
YM2203. A moved pin is refused, never patched blindly. `python -m blktigerrecomp deps` fetches them.
"""
from __future__ import annotations

from pathlib import Path

from .common import EXTERNAL, ConversionError, run

PINS = {
    'geolith-libretro': ('https://github.com/libretro/geolith-libretro.git',
                         '2dc88e3fa72ff404213a65d6eb5bb33baa687f73'),
    'ymfm': ('https://github.com/aaronsgiles/ymfm.git', '81aec25ccbb98f4873a255f7551ac4dadac59b4a'),
}


def head(path: Path) -> str:
    return run(['git', '-C', path, 'rev-parse', 'HEAD']).strip()


def require(name: str, emit=print) -> Path:
    url, revision = PINS[name]
    target = EXTERNAL / name
    if not (target / '.git').exists():
        emit(f'Downloading pinned {name} ({revision[:7]})...')
        EXTERNAL.mkdir(parents=True, exist_ok=True)
        run(['git', 'clone', '--no-checkout', url, target], timeout=900)
        run(['git', '-C', target, 'fetch', '--depth', '1', 'origin', revision], timeout=900)
        run(['git', '-C', target, 'checkout', '--detach', revision], timeout=900)
    if head(target) != revision:
        raise ConversionError(f'external/{name} is at {head(target)[:7]}, not its pin {revision[:7]}. '
                              f'Check it out at {revision} (the generators adapt that exact text).')
    if run(['git', '-C', target, 'status', '--porcelain', '--untracked-files=no']).strip():
        raise ConversionError(f'external/{name} has local edits; restore it (it is read only).')
    return target


def require_all(emit=print) -> dict[str, Path]:
    return {name: require(name, emit) for name in PINS}
