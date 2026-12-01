#!/usr/bin/env python3
"""Check the contrast of the shipped tuner palettes after display quantization."""

import ctypes
import itertools
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
SOURCES = ('ipod-video/rockbox_radio.c', 'radio-lite/rockbox_radio_lite.c')
PREFIX = r'''
#include <stdint.h>
#define HAVE_LCD_COLOR 1
#define MAX(x, y) ((x) > (y) ? (x) : (y))
#ifdef RGB565
#define LCD_RGBPACK(r, g, b) ((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
#else
#define LCD_RGBPACK(r, g, b) (((r) << 16) | ((g) << 8) | (b))
#endif
'''
WRAPPERS = r'''
const unsigned int *preset_colors(int id) { return theme_palettes[id]; }
const unsigned int *custom_colors(const uint8_t input[6]) {
    static unsigned int result[THEME_ROLE_COUNT];
    struct theme_config config = classic_theme;
    for (int i = 0; i < 3; ++i) {
        config.accent[i] = input[i];
        config.tint[i] = input[3 + i];
    }
    build_custom_palette(&config, result);
    return result;
}
const char *name(int id) { return theme_names[id]; }
'''
EXPECTED = ('Classic Green', 'Amber Dash', 'Ice Blue', 'Neon Plum', 'High Contrast', 'Custom')
LINEAR = tuple(v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
               for v in (level / 255 for level in range(256)))


def colors(pixel, rgb565):
    if rgb565:
        r, g, b = pixel >> 11, (pixel >> 5) & 63, pixel & 31
        return (r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)
    return (pixel >> 16) & 255, (pixel >> 8) & 255, pixel & 255


def luminance(rgb):
    return .2126 * LINEAR[rgb[0]] + .7152 * LINEAR[rgb[1]] + .0722 * LINEAR[rgb[2]]


def verify_palette(palette, rgb565):
    bg, panel, accent, highlight, text, muted, line = (colors(v, rgb565) for v in palette[:7])
    assert luminance(bg) < luminance(panel) < luminance(line), (bg, panel, line)
    base = luminance(panel) + .05
    for color in (accent, highlight, text, muted):
        assert (luminance(color) + .05) / base >= 4.5, (color, panel)


def verify(source, folder, rgb565):
    section = re.search(r'(?ms)^/\* Shared theme_palette: begin \*/\n(.*?)^/\* Shared theme_palette: end \*/$',
                        (ROOT / source).read_text(encoding='utf-8'))
    assert section
    c_file = folder / 'theme.c'
    c_file.write_text(PREFIX + section[1] + WRAPPERS, encoding='utf-8')
    library = folder / ('theme.dll' if os.name == 'nt' else 'theme.so')
    cc = shlex.split(os.environ.get('CC', 'gcc'), posix=os.name != 'nt')
    flags = ['-std=c99', '-Wall', '-Wextra', '-Werror', '-shared']
    if os.name != 'nt':
        flags.append('-fPIC')
    if rgb565:
        flags.append('-DRGB565')
    subprocess.run([*cc, *flags, str(c_file), '-o', str(library)], check=True)
    api = ctypes.CDLL(str(library))
    api.name.argtypes, api.name.restype = [ctypes.c_int], ctypes.c_char_p
    api.preset_colors.argtypes = [ctypes.c_int]
    api.custom_colors.argtypes = [ctypes.POINTER(ctypes.c_uint8)]
    api.preset_colors.restype = api.custom_colors.restype = ctypes.POINTER(ctypes.c_uint)
    assert tuple(api.name(i).decode() for i in range(len(EXPECTED))) == EXPECTED
    assert len({api.preset_colors(i)[0] for i in range(len(EXPECTED) - 1)}) == len(EXPECTED) - 1
    for i in range(len(EXPECTED) - 1):
        verify_palette(api.preset_colors(i), rgb565)
    if not rgb565:
        assert list(api.preset_colors(0)[:7]) == [
            0x050C0B, 0x0C1514, 0x82EFA4, 0xFFB856, 0xDFF0D9, 0x799F91, 0x274C3D,
        ]
    for sliders in itertools.product(range(0, 256, 51), repeat=6):
        verify_palette(api.custom_colors((ctypes.c_uint8 * 6)(*sliders)), rgb565)
    if os.name == 'nt':
        import _ctypes
        _ctypes.FreeLibrary(api._handle)
    print(f'{source}: presets and custom contrast passed in {"RGB565" if rgb565 else "RGB888"}')


if __name__ == '__main__':
    for edition, rgb565 in itertools.product(SOURCES, (False, True)):
        with tempfile.TemporaryDirectory() as temp:
            verify(edition, Path(temp), rgb565)
