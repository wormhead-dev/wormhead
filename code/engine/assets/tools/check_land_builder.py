# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks wh-assets' land.dat writer and builder against WA.exe's own files,
without running WA.exe:

  roundtrip  every land.dat given with --land (default: the game's DATA/land.dat)
             reads and writes back to the same bytes
  recorded   with WH_RECORDINGS_DIR or --recordings: for every setup recording
             (the setup/ folder), the replay's map block builds to the land.dat
             whose SHA-256 WA.exe's replay worker left (S0), with the limits
             its S0 settings decide
  dataset    with WH_REPLAYS_DIR or --replays: every PNG replay builds; those
             with a setup recording are compared by hash, the rest only build
             (their limits are guessed: the gate closed, the quota raising the
             limit from logic 72)

The work goes through wh-assets-land-builder (built with the vs-x64 preset);
the theme archives come from the game folder (WA_GAME_DIR). Exits 1 on any
failure.

    python code/engine/assets/tools/check_land_builder.py [--game-dir WA] [--builder PATH]
"""
import argparse
import hashlib
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

CODE = Path(__file__).resolve().parents[4]

SETTINGS_LOGIC = 0xD778
SETTINGS_TEAM_COUNT = 0x44C
SETTINGS_ROSTER = 0x450
ROSTER_SIZE = 0xBB8
ROSTER_WORM_COUNT = 0xBB4
SETTINGS_D935 = 0xD935
SCHEME_WORMS_BYTE = 0x11


class Reader:
    def __init__(self, data):
        self.data = data
        self.pos = 0

    def take(self, count):
        out = self.data[self.pos:self.pos + count]
        if len(out) != count:
            raise ValueError('truncated recording')
        self.pos += count
        return out

    def u8(self):
        return self.take(1)[0]

    def u16(self):
        return struct.unpack('<H', self.take(2))[0]

    def u32(self):
        return struct.unpack('<I', self.take(4))[0]

    def block(self):
        return self.take(self.u32())


def read_recording(path):
    """The origin, the map block, S0's settings, scheme and land.dat hash of a format-4 recording."""
    reader = Reader(path.read_bytes())
    if reader.take(8) != b'WASIMREC' or reader.u32() != 4:
        return None
    origin = reader.block().decode('latin-1')
    reader.take(32 + 8 + 4 + 1 + 1)
    if not reader.u8():
        return None
    reader.block()
    reader.u16()
    map_block = reader.block()
    if not reader.u8():
        return None
    settings = reader.block()
    scheme = reader.take(402)
    reader.u32()
    land_sha = reader.take(32).hex()
    return {'origin': origin, 'map_block': map_block, 'settings': settings, 'scheme': scheme, 'land_sha256': land_sha}


def limits_from_worker(settings, scheme):
    """The landscape builder's limits, from S0's block and active scheme."""
    logic = struct.unpack_from('<i', settings, SETTINGS_LOGIC)[0]
    teams = settings[SETTINGS_TEAM_COUNT]
    worms = sum(struct.unpack_from('<I', settings, SETTINGS_ROSTER + ROSTER_SIZE * team + ROSTER_WORM_COUNT)[0]
                for team in range(teams))
    d935 = settings[SETTINGS_D935]
    gate = (logic >= 59 and worms > 18) or (logic >= 58 and (scheme[SCHEME_WORMS_BYTE] >= 8 or d935 not in (0, 8)))
    water_cap = '50' if logic < 72 else '-'  # the old-peer test is not reproduced; no PNG replay is below 72
    return (300 if gate else 32), (1 if logic >= 72 else 0), water_cap


def map_block_of_replay(data):
    """A .WAgame's map descriptor: "WA", u16 container format, u32 size and the bytes."""
    if data[:2] != b'WA':
        return None
    size = struct.unpack_from('<I', data, 4)[0]
    return data[8:8 + size]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--game-dir', type=Path, default=os.environ.get('WA_GAME_DIR', 'WA'))
    parser.add_argument('--builder', type=Path,
                        default=CODE / 'build/vs-x64/code/engine/assets/Debug/wh-assets-land-builder.exe')
    parser.add_argument('--land', type=Path, action='append')
    recordings_dir = os.environ.get('WH_RECORDINGS_DIR')
    parser.add_argument('--recordings', type=Path, default=Path(recordings_dir) / 'setup' if recordings_dir else None)
    parser.add_argument('--replays', type=Path, default=os.environ.get('WH_REPLAYS_DIR'))
    args = parser.parse_args()

    lands = args.land or [path for path in [args.game_dir / 'DATA' / 'land.dat'] if path.exists()]
    work = Path(tempfile.mkdtemp(prefix='land-builder-'))
    cases = []
    expected = {}
    for index, land in enumerate(lands):
        output = work / f'roundtrip-{index}.dat'
        cases.append('\t'.join(['roundtrip', str(land), str(output)]))
        expected[output] = hashlib.sha256(land.read_bytes()).hexdigest()

    recorded = {}
    for path in sorted(args.recordings.glob('*.wasim')) if args.recordings else []:
        recording = read_recording(path)
        if recording is None:
            continue
        thm = work / f'{path.stem}.thm'
        thm.write_bytes(recording['map_block'])
        output = work / f'{path.stem}.land.dat'
        limit, raises, cap = limits_from_worker(recording['settings'], recording['scheme'])
        cases.append('\t'.join(['build', str(thm), str(limit), str(raises), str(cap), str(output)]))
        expected[output] = recording['land_sha256']
        recorded[Path(recording['origin']).stem] = True

    manifest = []
    if args.replays:
        manifest = [json.loads(line)
                    for line in (args.replays / 'manifest.jsonl').read_text(encoding='utf-8').splitlines()]
    unverified = []
    for entry in manifest:
        if entry['map_kind'] != 3 or Path(entry['file']).stem in recorded:
            continue
        block = map_block_of_replay((args.replays / entry['file']).read_bytes())
        thm = work / (Path(entry['file']).stem + '.thm')
        thm.write_bytes(block)
        output = work / (Path(entry['file']).stem + '.land.dat')
        raises = 1 if entry['logic_version'] >= 72 else 0
        cases.append('\t'.join(['build', str(thm), '32', str(raises), '-', str(output)]))
        unverified.append(output)

    if not cases:
        print('nothing to check: no land.dat, no setup recordings and no replays were given')
        return 1
    case_file = work / 'cases.txt'
    case_file.write_text('\n'.join(cases) + '\n', encoding='utf-8')
    run = subprocess.run([str(args.builder), str(args.game_dir), str(case_file)], capture_output=True, text=True)
    print(run.stdout, end='')
    failures = run.returncode != 0
    matched = 0
    for output, sha in expected.items():
        actual = hashlib.sha256(output.read_bytes()).hexdigest() if output.exists() else None
        if actual == sha:
            matched += 1
        else:
            failures = True
            print(f'MISMATCH {output.name}: expected {sha}, got {actual}')
    built = sum(1 for output in unverified if output.exists())
    print(f'{matched}/{len(expected)} files equal to WA.exe\'s; {built}/{len(unverified)} more PNG replays built '
          f'without a hash to compare; work in {work}')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
