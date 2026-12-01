#!/usr/bin/env python3
"""Embed shared station code in the two standalone Rockbox plugins."""

import argparse
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[1]
EDITIONS = ('ipod-video/rockbox_radio.c', 'radio-lite/rockbox_radio_lite.c')
SECTION = re.compile(r'(?ms)^/\* Shared ([a-z_]+): begin \*/\n(.*?)^/\* Shared \1: end \*/$')


def sync(check):
    shared = dict(SECTION.findall((ROOT / 'tools/station-shared.inc').read_text(encoding='utf-8')))
    if not shared:
        raise SystemExit('No station code sections found')
    for edition in EDITIONS:
        path = ROOT / edition
        original = path.read_text(encoding='utf-8')
        seen = set()

        def replace(match):
            key = match[1]
            if key in seen:
                raise SystemExit(f'{edition}: duplicate section {key}')
            seen.add(key)
            return f'/* Shared {key}: begin */\n{shared[key]}/* Shared {key}: end */'

        updated = SECTION.sub(replace, original)
        if seen != shared.keys():
            raise SystemExit(f'{edition}: missing shared sections: {shared.keys() - seen}')
        if updated != original:
            if check:
                raise SystemExit(f'{edition}: run tools/sync-station-code.py to refresh shared code')
            path.write_text(updated, encoding='utf-8', newline='\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    sync(parser.parse_args().check)
