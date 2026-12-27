"""Command line: ``python -m blktigerrecomp recompile <blktiger.zip> [options]`` (run from recompiler/, or through dragdrop/)."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

from .common import ConversionError


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(prog='blktigerrecomp', description='Capcom Black Tiger static recompiler (MinGW + Ninja).')
    sub = parser.add_subparsers(dest='command', required=True)
    rec = sub.add_parser('recompile', help='turn the blktiger romset ZIP into a native Windows port')
    rec.add_argument('rom', type=Path, help='MAME romset ZIP (set blktiger)')
    rec.add_argument('--title', help='window title and port folder name (default: Black Tiger)')
    rec.add_argument('--out', type=Path, help='port folder (default: .local/ports/<Title>)')
    rec.add_argument('--passes', type=int, default=3, help='refine passes (0 = build once, no refine)')
    rec.add_argument('--frames', type=int, default=7200, help='frames per refine run (default 7200, about two minutes)')
    rec.add_argument('--no-verify', action='store_true', help='skip the native-versus-interpreter check')
    rec.add_argument('--state', action='append', type=Path, default=[], metavar='FILE',
                     help='a save state (states/bt_N.state) to refine and verify from as well, e.g. in a later level; '
                          'kept with the port for later recompiles (repeatable)')
    ident = sub.add_parser('identify', help='check that a ZIP holds the blktiger set')
    ident.add_argument('rom', type=Path)
    sub.add_parser('deps', help='fetch and check the pinned third-party sources')
    args = parser.parse_args(argv)
    try:
        if args.command == 'recompile':
            from .pipeline import recompile
            recompile(args.rom, title=args.title, out=args.out, passes=max(0, min(args.passes, 10)),
                      frames=max(600, min(args.frames, 100000)), verify=not args.no_verify, states=args.state)
        elif args.command == 'identify':
            from . import romset
            found = romset.read_set(args.rom)
            print(f'{found.set_name}: {found.title} (sha256 {found.sha256[:16]})')
        elif args.command == 'deps':
            from . import deps
            deps.require_all()
            print('Dependencies present at their pinned revisions.')
        return 0
    except (ConversionError, ValueError, OSError) as error:
        print(f'ERROR: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
