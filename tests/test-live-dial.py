#!/usr/bin/env python3
"""Verify the shipped Live Dial code with a controlled clock and track lengths."""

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
#define HZ 100
#define BATCH_SIZE 24
#define BAND_COUNT 2
#define LIVE_DIAL 0
#define O_RDONLY 0
#define MIN(a, b) ((a) < (b) ? (a) : (b))

struct station_queue {
    uint16_t track[BATCH_SIZE];
    int length, next, last;
    bool off_air;
    uint32_t live_tick;
    unsigned long live_elapsed, live_duration;
};
static struct station_queue queues[BAND_COUNT];
static int settings[] = {1};
static int active = -1, position, reads, refills;
static long ticks;
static unsigned long elapsed, duration;
static const char now_path[] = "/now";
static char path[2];
static struct mp3entry { unsigned long length; } probe;
static unsigned long lengths[] = {6000, 10000, 3000, 0};

static bool read_path(int track) {
    path[0] = '0' + track;
    return true;
}
static bool fill_queue(int band) {
    struct station_queue *queue = &queues[band];
    ++refills;
    queue->track[0] = 2;
    queue->length = 1;
    queue->next = 0;
    return true;
}
static int mock_open(const char *file, int flags) {
    (void)flags;
    return file[0] - '0';
}
static int mock_close(int file) { return file; }
static bool mock_metadata(struct mp3entry *entry, int file, const char *name) {
    (void)name;
    ++reads;
    entry->length = lengths[file];
    return true;
}
static unsigned int pick(unsigned int count) { return count / 2; }

static const struct {
    const long *current_tick;
    int (*open)(const char *, int);
    int (*close)(int);
    bool (*get_metadata)(struct mp3entry *, int, const char *);
} api = {&ticks, mock_open, mock_close, mock_metadata};
#define rb (&api)
'''
CASES = r'''
int main(void) {
    unsigned long start = 0;
    struct station_queue *queue = &queues[0];
    *queue = (struct station_queue){.track = {0, 1}, .length = 2, .next = 1};
    active = 0;
    position = 0;
    ticks = 150;
    elapsed = 500;
    duration = 6000;
    park_live_station();
    assert(queue->off_air && queue->next == 0);
    assert(!seek_live_station(0, &start));
    active = 1;
    ticks += 200;
    assert(seek_live_station(0, &start));
    assert(start == 2500 && queue->next == 0 && reads == 0);
    ticks += 350;
    assert(seek_live_station(0, &start));
    assert(start == 0 && queue->next == 1 && reads == 1);
    ticks += 1100;
    assert(seek_live_station(0, &start));
    assert(start == 1000 && queue->track[queue->next] == 2 && refills == 1);

    *queue = (struct station_queue){
        .track = {0}, .length = 1, .off_air = true,
        .live_tick = UINT32_MAX - 99, .live_duration = 6000,
    };
    ticks = 0;
    assert(seek_live_station(0, &start) && start == 1000);
    ticks = LIVE_MAX_TICKS + 1;
    assert(seek_live_station(0, &start) && start == 3000);
    stop_live_dial();
    assert(!queue->off_air && queue->next == 1);
    assert(!seek_live_station(0, &start));

    *queue = (struct station_queue){
        .track = {3, 0}, .length = 2, .off_air = true,
        .live_tick = 5,
    };
    ticks = 10;
    assert(seek_live_station(0, &start) && queue->next == 1 && start == 50);
    settings[LIVE_DIAL] = 0;
    assert(!seek_live_station(0, &start));
    return 0;
}
'''


def verify(source, folder):
    match = re.search(r'(?ms)^/\* Shared live_dial: begin \*/\n(.*?)^/\* Shared live_dial: end \*/$',
                      (ROOT / source).read_text(encoding='utf-8'))
    assert match
    c_file, executable = folder / 'live.c', folder / 'live.exe'
    c_file.write_text(PREFIX + match[1] + CASES, encoding='utf-8')
    compiler = shlex.split(os.environ.get('CC', 'gcc'), posix=os.name != 'nt')
    subprocess.run([*compiler, '-std=c99', '-Wall', '-Wextra', '-Werror',
                    str(c_file), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
    print(f'{source}: Live Dial timing, boundary, refill and clock wrap passed')


if __name__ == '__main__':
    for edition in SOURCES:
        with tempfile.TemporaryDirectory() as temp:
            verify(edition, Path(temp))
