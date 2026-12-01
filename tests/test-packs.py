#!/usr/bin/env python3
"""Verify the station-pack format from both shipped C files."""

import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
SOURCES = ('ipod-video/rockbox_radio.c', 'radio-lite/rockbox_radio_lite.c')
PREFIX = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/types.h>

struct station {
    uint16_t from, to;
    bool visible;
    char name[33], genre[552], composer[552], playlist[260], jingle[260];
};
static unsigned char file[2048];
static size_t position, size;

static ssize_t mock_read(int fd, void *target, size_t count) {
    (void)fd;
    if (count > size - position) count = size - position;
    memcpy(target, file + position, count);
    position += count;
    return count;
}
static ssize_t mock_write(int fd, const void *input, size_t count) {
    (void)fd;
    if (count > sizeof(file) - position) return -1;
    memcpy(file + position, input, count);
    position += count;
    size = position;
    return count;
}
static const struct {
    ssize_t (*read)(int, void *, size_t);
    ssize_t (*write)(int, const void *, size_t);
    size_t (*strlen)(const char *);
    void *(*memset)(void *, int, size_t);
    void *(*memchr)(const void *, int, size_t);
} api = {mock_read, mock_write, strlen, memset, memchr};
#define rb (&api)

static bool valid_years(const struct station *station) {
    return station->from <= 9999 && station->to <= 9999 &&
           (!station->from || !station->to || station->from <= station->to);
}
'''
TEST = r'''
int main(void) {
    struct station input = {
        .from = 1962, .to = 1975, .visible = true,
        .name = "Soir\xc3\xa9" "e", .genre = "Jazz", .composer = "First; Second",
        .jingle = "/private/station-id.mp3",
    }, output;
    assert(write_pack_station(0, &input));
    size_t complete = size;
    for (size_t prefix = 0; prefix < complete; ++prefix) {
        position = 0;
        size = prefix;
        assert(!read_pack_station(0, &output));
    }
    position = 0;
    size = complete;
    assert(read_pack_station(0, &output) && pack_at_end(0));
    assert(output.visible && output.from == 1962 && output.to == 1975);
    assert(!strcmp(input.name, output.name) && !strcmp(input.genre, output.genre));
    assert(!strcmp(input.composer, output.composer) && !output.playlist[0] && !output.jingle[0]);
    file[4] = 2;
    position = 0;
    assert(!read_pack_station(0, &output));
    file[4] = 1;
    file[8] = 0;
    position = 0;
    assert(!read_pack_station(0, &output));

    input.visible = false;
    strcpy(input.playlist, "/private/ride.m3u8");
    position = 0;
    assert(write_pack_station(0, &input));
    position = 0;
    assert(read_pack_station(0, &output) && pack_at_end(0));
    assert(!strcmp(output.playlist, "?") && !output.jingle[0]);
    assert(!output.visible && !output.composer[0] && !output.genre[0]);

    size = position = 0;
    input.playlist[0] = 0;
    memset(input.composer, 'x', sizeof(input.composer) - 1);
    input.composer[sizeof(input.composer) - 1] = 0;
    assert(write_pack_station(0, &input));
    unsigned char trailing = '!';
    assert(mock_write(0, &trailing, 1) == 1);
    position = 0;
    assert(read_pack_station(0, &output) && !pack_at_end(0));
    assert(!strcmp(output.composer, input.composer));
    return 0;
}
'''


def verify(source, folder):
    match = re.search(r'(?ms)^/\* Shared pack_format: begin \*/\n(.*?)^/\* Shared pack_format: end \*/$',
                      (ROOT / source).read_text(encoding='utf-8'))
    assert match
    c_file, executable = folder / 'packs.c', folder / 'packs.exe'
    c_file.write_text(PREFIX + match[1] + TEST, encoding='utf-8')
    compiler = shlex.split(os.environ.get('CC', 'gcc'), posix=os.name != 'nt')
    subprocess.run([*compiler, '-std=c99', '-Wall', '-Wextra', '-Werror', str(c_file),
                    '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
    print(f'{source}: portable pack round-trip, truncated inputs, embedded NUL, and bounds passed')


if __name__ == '__main__':
    for edition in SOURCES:
        with tempfile.TemporaryDirectory() as temp:
            verify(edition, Path(temp))
