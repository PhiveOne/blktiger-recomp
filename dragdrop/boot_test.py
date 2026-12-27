"""Starts a built Black Tiger port without a window: python dragdrop/boot_test.py "<port folder>" [frames]

It passes when the port runs to the end with a picture and sound. How it looks and plays is for a person to judge.

License: GPL-3.0-or-later (written for these projects, 2026-12-26).
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import frontend  # noqa: E402
from blktiger_dragdrop import MACHINE  # noqa: E402

if __name__ == '__main__':
    sys.exit(frontend.boot_main(MACHINE, sys.argv[1:]))
