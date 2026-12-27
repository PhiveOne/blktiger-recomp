"""The Black Tiger romset (MAME set `blktiger`, Capcom, 1987): its ROM files, regions, inputs and DIP switches.

From MAME's src/mame/capcom/blktiger.cpp (BSD-3-Clause; see licenses/mame-blktiger.md). Members of the ZIP are matched by
CRC32 and size, then checked against the SHA-1 when read, so renamed members are accepted. Nothing is extracted or written
beside the ZIP. The clones (blktigera, blkdrgon, the bootlegs) are not described: only the parent set is recognised.
"""
from __future__ import annotations

import hashlib
from dataclasses import dataclass
from pathlib import Path
from zipfile import ZipFile

from .common import ConversionError

SET = 'blktiger'
TITLE = 'Black Tiger'
ROTATION = 0
REGIONS = {'maincpu': 0x50000, 'audiocpu': 0x8000, 'mcu': 0x1000, 'chars': 0x8000, 'tiles': 0x40000, 'sprites': 0x40000,
           'proms': 0x400}
# (region, file, offset, size, crc32, sha1)
ROMS = (
    ('maincpu', 'bdu-01a.5e', 0x00000, 0x08000, 0xa8f98f22, 'f77c0d0ebf3e52a21d2c0c5004350a408b8e6d24'),
    ('maincpu', 'bdu-02a.6e', 0x10000, 0x10000, 0x7bef96e8, '6d05a73d8400dead78c561b904bf6ef8311e7b91'),
    ('maincpu', 'bdu-03a.8e', 0x20000, 0x10000, 0x4089e157, '7972b1c745057802d4fd66d88b0101eb3c03e701'),
    ('maincpu', 'bd-04.9e', 0x30000, 0x10000, 0xed6af6ec, 'bed303c51bcddf233ad0701306d557a60ce9f5a5'),
    ('maincpu', 'bd-05.10e', 0x40000, 0x10000, 0xae59b72e, '6e72214b71f2f337af236c8be891a18570cb6fbb'),
    ('audiocpu', 'bd-06.1l', 0x0000, 0x8000, 0x2cf54274, '87df100c65999ba1e9d358ffd0fe4bba23ae0efb'),
    ('mcu', 'bd.6k', 0x0000, 0x1000, 0xac7d14f1, '46fd6b43f10312e3e8d3c9e0c0fd616af98fdbad'),
    ('chars', 'bd-15.2n', 0x00000, 0x08000, 0x70175d78, '2f02be2785d1824002145ea20db79821d0393929'),
    ('tiles', 'bd-12.5b', 0x00000, 0x10000, 0xc4524993, '9aa6c58004ca1117e5ac44ba8fc51e9128b921b8'),
    ('tiles', 'bd-11.4b', 0x10000, 0x10000, 0x7932c86f, 'b3b1bc1e2b0db5c2eb8772f8a2c35129cc80d511'),
    ('tiles', 'bd-14.9b', 0x20000, 0x10000, 0xdc49593a, 'e4ef42ba9f238fd43c8217657c92896f31d3912c'),
    ('tiles', 'bd-13.8b', 0x30000, 0x10000, 0x7ed7a122, '3acc6d4c9731db0609c2e26e3bd255847149ca33'),
    ('sprites', 'bd-08.5a', 0x00000, 0x10000, 0xe2f17438, '3e5fdae07d40febedc59c7c7c4d9c6f0d72b58b5'),
    ('sprites', 'bd-07.4a', 0x10000, 0x10000, 0x5fccbd27, '33c55aa9c12b3121ca5c3b4c39a9b152b6946461'),
    ('sprites', 'bd-10.9a', 0x20000, 0x10000, 0xfc33ccc6, 'd492626a88565c2626f98ecb1d74535f1ad68e4c'),
    ('sprites', 'bd-09.8a', 0x30000, 0x10000, 0xf449de01, 'f6b40e9eb2471b89c42ab84f4214295d284db0c3'),
    ('proms', 'bd01.8j', 0x0000, 0x0100, 0x29b459e5, '0034734a533df3dea16b7b48e072485d7f26f850'),
    ('proms', 'bd02.9j', 0x0100, 0x0100, 0x8b741e66, '6c1fda59936a7217b05949f5c54b1f91f4b49dbe'),
    ('proms', 'bd03.11k', 0x0200, 0x0100, 0x27201c75, 'c54d87f06bfe0b0908389c005014d97156e272c2'),
    ('proms', 'bd04.11l', 0x0300, 0x0100, 0xe5490b68, '40f9f92efe7dd97b49144aec02eb509834056915'),
)
# MAME does not use the PROMs (their place in the video timing and priority is unknown); the board model does not either.
RUNTIME_REGIONS = ('maincpu', 'audiocpu', 'mcu', 'chars', 'tiles', 'sprites')

# Inputs: (port, mask, host action, player). Ports: 0 IN0, 1 P1, 2 P2 (bt_machine.h). Host actions (runtime/host/bt_host.h):
# B1-B2 = 0-1, Start 6, Coin 7, Up 8, Down 9, Left 10, Right 11.
INPUTS = tuple((player, mask, action, player) for player in (1, 2) for mask, action in
               ((0x01, 11), (0x02, 10), (0x04, 9), (0x08, 8), (0x10, 0), (0x20, 1))) + (
    (0, 0x01, 6, 1), (0, 0x02, 6, 2), (0, 0x40, 7, 1), (0, 0x80, 7, 2))

_COIN = ((0, '4 Coins/1 Credit'), (1, '3 Coins/1 Credit'), (2, '2 Coins/1 Credit'), (7, '1 Coin/1 Credit'),
         (6, '1 Coin/2 Credits'), (5, '1 Coin/3 Credits'), (4, '1 Coin/4 Credits'), (3, '1 Coin/5 Credits'))
# DIP switches: (bank 0-2 = DSW0-DSW2 in MAME, mask, factory value, name, [(value, label)]), MAME's order and wording.
DIPS = (
    (0, 0x07, 0x07, 'Coin A', _COIN),
    (0, 0x38, 0x38, 'Coin B', tuple((v << 3, label) for v, label in _COIN)),
    (0, 0x40, 0x40, 'Flip Screen', ((0x40, 'Off'), (0x00, 'On'))),
    (0, 0x80, 0x80, 'Test', ((0x80, 'Off'), (0x00, 'On'))),
    (1, 0x03, 0x03, 'Lives', ((0x02, '2'), (0x03, '3'), (0x01, '5'), (0x00, '7'))),
    (1, 0x1c, 0x0c, 'Difficulty', ((0x1c, '1 (Easiest)'), (0x18, '2'), (0x14, '3'), (0x10, '4'), (0x0c, '5 (Normal)'),
                                   (0x08, '6'), (0x04, '7'), (0x00, '8 (Hardest)'))),
    (1, 0x20, 0x20, 'Demo Sounds', ((0x00, 'Off'), (0x20, 'On'))),
    (1, 0x40, 0x40, 'Allow Continue', ((0x00, 'No'), (0x40, 'Yes'))),
    (1, 0x80, 0x00, 'Cabinet', ((0x00, 'Upright'), (0x80, 'Cocktail'))),
    (2, 0x01, 0x01, 'Freeze', ((0x01, 'Off'), (0x00, 'On'))),
)
# Unused DIP bits read high, so a bank's factory value starts from 0xff with its switches applied.
FACTORY = tuple((0xff & ~sum(mask for b, mask, *_ in DIPS if b == bank)) | sum(v for b, _, v, *_ in DIPS if b == bank)
                for bank in range(3))
# The high scores the game keeps only in RAM, from MAME's hiscore.dat (plugins/hiscore, CC0):
# (address, length, first byte, last byte) of the ranking table and of the high score on screen.
HISCORE = ((0xe200, 0x50, 0x00, 0x20), (0xe1e0, 0x08, 0x00, 0x00))


@dataclass(frozen=True)
class BtSet:
    path: Path
    set_name: str
    title: str
    regions: dict          # region name -> its bytes, as MAME assembles them
    sha256: str            # over every ROM in catalogue order: the identity of this romset


def read_set(path: Path) -> BtSet:
    """Match every ROM by CRC32 + size, check its SHA-1, and return the assembled set; a missing or wrong file is an error."""
    path = Path(path)
    if not path.is_file():
        raise ConversionError(f'No such file: {path}')
    regions = {name: bytearray(size) for name, size in REGIONS.items()}
    digest, missing = hashlib.sha256(), []
    with ZipFile(path) as archive:
        infos = {(info.CRC, info.file_size): info for info in archive.infolist() if not info.is_dir()}
        for region, name, offset, size, crc, sha1 in ROMS:
            member = infos.get((crc, size))
            if member is None:
                missing.append(name)
                continue
            data = archive.read(member)
            if hashlib.sha1(data).hexdigest() != sha1:
                raise ConversionError(f'{name} in {path.name} does not match the {SET} set (SHA-1).')
            regions[region][offset:offset + size] = data
            digest.update(data)
    if missing:
        raise ConversionError(f'{path.name} is not a complete {SET} set; missing: {", ".join(missing)}')
    return BtSet(path, SET, TITLE, {name: bytes(data) for name, data in regions.items()}, digest.hexdigest())


def write_board(directory: Path, game_set: BtSet) -> dict[str, bytes]:
    directory.mkdir(parents=True, exist_ok=True)
    for name in RUNTIME_REGIONS:
        target = directory / (name + '.bin')
        if not target.is_file() or target.read_bytes() != game_set.regions[name]:
            target.write_bytes(game_set.regions[name])
    (directory / 'board.txt').write_text(f'set {SET}\nrotation {ROTATION}\n', encoding='ascii', newline='\n')
    return game_set.regions
