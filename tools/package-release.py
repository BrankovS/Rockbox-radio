#!/usr/bin/env python3
"""Verify the checked-in release inputs and package the two release assets."""

import argparse
import hashlib
from pathlib import Path
import re
import shutil
import struct
import zipfile


ROOT = Path(__file__).resolve().parents[1]
FULL = 'ipod-video/rockbox_radio.rock'
SOURCES = {
    'ipod-video': ('rockbox_radio.c', 'rockbox-radio.patch'),
    'radio-lite': ('rockbox_radio_lite.c', 'rockbox-radio-lite.patch'),
}
INPUTS = {FULL, *(f'{folder}/{name}' for folder, pair in SOURCES.items() for name in pair)}


def verify(version):
    manifest = (ROOT / 'releases' / f'{version}.sha256').read_text(encoding='ascii')
    checked = set()
    for line in manifest.splitlines():
        digest, relative = line.split('  ', 1)
        if relative not in INPUTS or relative in checked:
            raise SystemExit(f'Unexpected path in release manifest: {relative}')
        if hashlib.sha256((ROOT / relative).read_bytes()).hexdigest() != digest:
            raise SystemExit(f'Checksum failed: {relative}')
        checked.add(relative)
    if checked != INPUTS:
        raise SystemExit('Release manifest is incomplete')

    for folder, (name, patch) in SOURCES.items():
        directory = ROOT / folder
        content = (directory / patch).read_bytes().split(f'+++ b/apps/plugins/{name}\n'.encode(), 1)[1]
        hunk, *lines = content.splitlines(keepends=True)
        if hunk != f'@@ -0,0 +1,{len(lines)} @@\n'.encode() or not all(line.startswith(b'+') for line in lines):
            raise SystemExit(f'Invalid source hunk: {folder}/{patch}')
        if b''.join(line[1:] for line in lines) != (directory / name).read_bytes():
            raise SystemExit(f'Mismatched C file and patch: {folder}')

    binary = (ROOT / FULL).read_bytes()
    magic, target, api, load, end, entry = struct.unpack_from('<IHHIII', binary)
    if (magic, target, api) != (0x526F634B, 15, 273) or not load <= entry < load + len(binary) <= end:
        raise SystemExit('The iPod Video plugin header is invalid')
    for name in ('rockbox_radio.c', 'rockbox-radio.patch', 'rockbox_radio.rock'):
        if (ROOT / name).read_bytes() != (ROOT / 'ipod-video' / name).read_bytes():
            raise SystemExit(f'Legacy root path is out of sync: {name}')


def package(version, output):
    verify(version)
    output.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(ROOT / FULL, output / 'rockbox_radio.rock')
    readme = (ROOT / 'radio-lite/README.md').read_text(encoding='utf-8')
    readme = readme.replace('../docs/', '').replace('../LICENSE', 'LICENSE')
    files = {
        'README.md': readme.encode(),
        'LICENSE': (ROOT / 'LICENSE').read_bytes(),
        'rockbox_radio_lite.c': (ROOT / 'radio-lite/rockbox_radio_lite.c').read_bytes(),
        'rockbox-radio-lite.patch': (ROOT / 'radio-lite/rockbox-radio-lite.patch').read_bytes(),
        'tuner.png': (ROOT / 'radio-lite/tuner.png').read_bytes(),
    }
    for name in ('windows-build.patch', 'composer-stations.md', 'station-playback.md',
                 'packs-and-station-ids.md', 'verification.md'):
        files[name] = (ROOT / 'docs' / name).read_bytes()
    archive_path = output / f'rockbox-radio-lite-source-{version[1:]}.zip'
    with zipfile.ZipFile(archive_path, 'w', compression=zipfile.ZIP_DEFLATED) as archive:
        for name, content in sorted(files.items()):
            entry = zipfile.ZipInfo(f'rockbox-radio-lite/{name}', date_time=(2020, 1, 1, 0, 0, 0))
            archive.writestr(entry, content, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(archive_path) as archive:
        if archive.testzip() is not None or any(archive.read(f'rockbox-radio-lite/{name}') != data
                                                for name, data in files.items()):
            raise SystemExit('Lite source archive verification failed')
    for path in (output / 'rockbox_radio.rock', archive_path):
        print(f'{path.name}  {hashlib.sha256(path.read_bytes()).hexdigest()}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('version')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if not re.fullmatch(r'v\d+\.\d+\.\d+', args.version):
        parser.error('version must use vMAJOR.MINOR.PATCH')
    package(args.version, args.output)
