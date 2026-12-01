#!/usr/bin/env python3
"""Refresh the checked-in Unicode fold tables from Python's Unicode database."""

from pathlib import Path
import re
import unicodedata


def fold_tables():
    singles, multiples = [], []
    for code in range(128, 0x110000):
        char = chr(code)
        values = tuple(map(ord, char.casefold()))
        if values == (code,):
            continue
        if len(values) == 1:
            singles.append((code, values[0] - code))
        else:
            multiples.append((code, values))

    ranges = []
    cursor = 0
    while cursor < len(singles):
        first, delta = singles[cursor]
        last, step = first, 1
        cursor += 1
        if cursor < len(singles) and singles[cursor][1] == delta:
            stride = singles[cursor][0] - first
            if stride in (1, 2):
                step = stride
                while cursor < len(singles) and singles[cursor] == (last + step, delta):
                    last += step
                    cursor += 1
        ranges.append(f'    {{0x{first:x}, 0x{last:x}, {delta}, {step}}},')

    expansions = []
    for code, values in multiples:
        assert 2 <= len(values) <= 3
        padded = values + (0,) * (3 - len(values))
        expansions.append('    {0x%x, {0x%x, 0x%x, 0x%x}},' % (code, *padded))

    return '\n'.join([
        f'/* Unicode {unicodedata.unidata_version} default case folding. */',
        'static const struct fold_range fold_ranges[] = {', *ranges, '};', '',
        'static const struct fold_expansion fold_expansions[] = {', *expansions, '};', '',
    ])


if __name__ == '__main__':
    path = Path(__file__).with_name('station-shared.inc')
    original = path.read_text(encoding='utf-8')
    updated, count = re.subn(r'(?ms)(^/\* Fold tables: begin \*/\n).*?(^/\* Fold tables: end \*/)',
                             lambda match: match[1] + fold_tables() + match[2], original)
    assert count == 1
    path.write_text(updated, encoding='utf-8', newline='\n')
