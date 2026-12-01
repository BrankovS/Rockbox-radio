#!/usr/bin/env python3
"""Exercise the station code in each standalone edition with a host C compiler."""

import ctypes
import itertools
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile
import unicodedata


ROOT = Path(__file__).resolve().parents[1]
EDITIONS = ('ipod-video/rockbox_radio.c', 'radio-lite/rockbox_radio_lite.c')
SECTION = re.compile(r'(?ms)^/\* Shared ([a-z_]+): begin \*/\n(.*?)^/\* Shared \1: end \*/$')
CASEFOLD_VERSION = re.compile(r'/\* Unicode ([\d.]+) default case folding\. \*/')

MOCK_API = r'''
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ARRAYLEN(a) (sizeof(a) / sizeof((a)[0]))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define UNTAGGED "<Untagged>"
#define TAGCACHE_BUFSZ 552
#define STATION_NAME_SIZE 33
enum { tag_genre, tag_composer, ACTION_NONE, ACTION_STD_MENU, ACTION_STD_CANCEL,
       SYS_USB_CONNECTED, CONTEXT_LIST, TIMEOUT_NOBLOCK, HZ = 100 };
#define TIME_AFTER(a,b) ((a) > (b))

struct station {
    uint16_t from, to;
    bool visible;
    char name[STATION_NAME_SIZE], genre[TAGCACHE_BUFSZ], composer[TAGCACHE_BUFSZ], playlist[260];
};
struct fake_search { int idx_id; };
struct gui_synclist { int unused; };
struct simplelist_info {
    int selection;
    const char *(*get_name)(int, void *, char *, size_t);
    int (*action_callback)(int, struct gui_synclist *);
    bool hide_theme;
    int count;
    void *data;
};

static long ticks;
static bool usb;
static struct station draft;
static struct fake_search search;
static uint16_t candidate_buffer[32768];
static uint16_t *candidates = candidate_buffer;
static unsigned capacity = ARRAYLEN(candidate_buffer);
static const char *media_genre, *media_composer;
static unsigned retrieved;
static const char *const *database;
static unsigned db_count, db_next, selected_row;
static unsigned presented_count, picker_full;
static char presented[45000];

static void handle_usb(long action) {(void)action; usb = true;}
static void flush_radio(void *unused) {(void)unused;}
static void yield_noop(void) {}
static void splash(int timeout, const char *message) {
    (void)timeout;
    if (strstr(message, "List is full")) ++picker_full;
}
static int get_action(int context, int timeout) {(void)context; (void)timeout; return ACTION_NONE;}
static int kbd_input(char *value, int size, unsigned short *layout) {
    (void)value; (void)size; (void)layout; return -1;
}
static size_t copy_string(char *out, const char *text, size_t size) {
    size_t length = strlen(text);
    if (size) {
        size_t count = MIN(length, size - 1);
        memcpy(out, text, count);
        out[count] = 0;
    }
    return length;
}
static unsigned ascii_lower(unsigned c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int compare_n_ascii(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        unsigned x = ascii_lower((unsigned char)a[i]), y = ascii_lower((unsigned char)b[i]);
        if (x != y || !x) return (int)x - (int)y;
    }
    return 0;
}
static int compare_ascii(const char *a, const char *b) {
    return compare_n_ascii(a, b, MIN(strlen(a), strlen(b)) + 1);
}
static bool retrieve(struct fake_search *state, int idx_id, int tag, char *out, long size) {
    (void)state; (void)idx_id;
    ++retrieved;
    const char *text = tag == tag_genre ? media_genre : media_composer;
    if (!text) return false;
    copy_string(out, text, size);
    return true;
}
static bool db_search(struct fake_search *state, int tag) {(void)state; (void)tag; db_next = 0; return true;}
static bool db_read(struct fake_search *state, char *out, long size) {
    (void)state;
    if (db_next == db_count) return false;
    copy_string(out, database[db_next++], size);
    return true;
}
static void db_finish(struct fake_search *state) {(void)state;}
static void list_init(struct simplelist_info *info, const char *title, int count, void *data) {
    (void)title;
    *info = (struct simplelist_info){.count = count, .data = data};
}
static bool list_show(struct simplelist_info *info) {
    presented_count = info->count;
    size_t used = 0;
    presented[0] = 0;
    for (int i = 2; i < info->count; ++i) {
        const char *label = info->get_name(i, info->data, NULL, 0);
        if (used + strlen(label) + 2 >= sizeof(presented)) break;
        used += snprintf(presented + used, sizeof(presented) - used, "%s\n", label);
    }
    info->selection = selected_row < (unsigned)info->count ? (int)selected_row : -1;
    return false;
}

static const struct {
    size_t (*strlen)(const char *);
    char *(*strchr)(const char *, int);
    int (*strncasecmp)(const char *, const char *, size_t);
    int (*strcmp)(const char *, const char *);
    int (*strcasecmp)(const char *, const char *);
    bool (*tagcache_retrieve)(struct fake_search *, int, int, char *, long);
    bool (*tagcache_search)(struct fake_search *, int);
    bool (*tagcache_get_next)(struct fake_search *, char *, long);
    void (*tagcache_search_finish)(struct fake_search *);
    int (*snprintf)(char *, size_t, const char *, ...);
    size_t (*strlcpy)(char *, const char *, size_t);
    char *(*strrchr)(const char *, int);
    void *(*memcpy)(void *, const void *, size_t);
    void *(*memset)(void *, int, size_t);
    void (*yield)(void);
    int (*get_action)(int, int);
    void (*qsort)(void *, size_t, size_t, int (*)(const void *, const void *));
    void (*splash)(int, const char *);
    void (*simplelist_info_init)(struct simplelist_info *, const char *, int, void *);
    bool (*simplelist_show_list)(struct simplelist_info *);
    int (*kbd_input)(char *, int, unsigned short *);
    const long *current_tick;
} api = { strlen, strchr, compare_n_ascii, strcmp, compare_ascii, retrieve,
          db_search, db_read, db_finish, snprintf, copy_string, strrchr, memcpy, memset, yield_noop,
          get_action, qsort, splash, list_init, list_show, kbd_input, &ticks };
#define rb (&api)
'''

WRAPPERS = r'''
int matches_composer(const char *text, const char *filter) {
    return composer_matches(text, filter);
}
int matches_station(int first, int last, const char *genre, const char *composer,
                    int year, const char *track_genre, const char *track_composer) {
    char scratch[TAGCACHE_BUFSZ];
    draft = (struct station){.from = first, .to = last};
    copy_string(draft.genre, genre, sizeof(draft.genre));
    copy_string(draft.composer, composer, sizeof(draft.composer));
    media_genre = track_genre; media_composer = track_composer; retrieved = 0;
    return station_matches(&draft, year, scratch);
}
unsigned read_count(void) { return retrieved; }
const char *name_for(int first, int last, const char *genre, const char *composer) {
    static char name[STATION_NAME_SIZE];
    draft = (struct station){.from = first, .to = last};
    copy_string(draft.genre, genre, sizeof(draft.genre));
    copy_string(draft.composer, composer, sizeof(draft.composer));
    if (!has_filters(&draft)) return "";
    suggest_name(name);
    return name;
}
const char *labels_for(const char *const *values, unsigned count, unsigned row) {
    database = values; db_count = count; selected_row = row; picker_full = 0;
    char value[TAGCACHE_BUFSZ] = "";
    static char chosen[TAGCACHE_BUFSZ];
    edit_tag(tag_composer, value);
    copy_string(chosen, value, sizeof(chosen));
    return chosen;
}
const char *label_menu(void) { return presented; }
unsigned menu_count(void) { return presented_count; }
unsigned menu_full(void) { return picker_full; }
'''


def load_edition(source, folder):
    sections = dict(SECTION.findall(source.read_text(encoding='utf-8')))
    test_source = folder / 'stations.c'
    test_source.write_text(MOCK_API + '\n'.join(sections[name] for name in ('matching', 'names', 'picker')) +
                           WRAPPERS, encoding='utf-8')
    library = folder / ('stations.dll' if os.name == 'nt' else 'stations.so')
    args = ['-std=c99', '-O2', '-Wextra', '-Wall', '-Werror', '-shared']
    if os.name != 'nt':
        args.append('-fPIC')
    cc = shlex.split(os.environ.get('CC', 'gcc'), posix=os.name != 'nt')
    subprocess.run([*cc, *args, str(test_source), '-o', str(library)], check=True)
    dll = ctypes.CDLL(str(library))
    number, char = ctypes.c_int, ctypes.c_char_p
    dll.matches_composer.argtypes = [char, char]
    dll.matches_station.argtypes = [number, number, char, char, number, char, char]
    dll.name_for.argtypes, dll.name_for.restype = [number, number, char, char], char
    dll.labels_for.argtypes = [ctypes.POINTER(char), ctypes.c_uint, ctypes.c_uint]
    dll.labels_for.restype = dll.label_menu.restype = char
    return dll


def verify(dll, check_all_folds):
    match, station = dll.matches_composer, dll.matches_station
    names = b' Rainy Day Radio ; ;  Night Drive FM\t;rainy day radio;Melancholy FM; '
    for label in (b'rAINY day RADIO', b'\tNight Drive FM ', b'melancholy fm'):
        assert match(names, label), label
    for no in (b'', b'\t ', b'Rainy', b'Rainy Day Radio Extended', b'Unknown', b'<Untagged>'):
        assert not match(names, no), no
    for empty in (b'', b' ;\t;; ', b'<Untagged>', b'<UNTAGGED>; '):
        assert not match(empty, b'Rainy Day Radio')
    assert match(b'Solo', b'solo') and not match(b'Solo Extended', b'solo')
    assert match(b'Solo;  Other', b'solo;  OTHER')  # Legacy saved value.
    assert not match(b'Solo; Also;  Other', b'Solo;  Other')
    assert match('\u00a0Straẞe;\u2003ÉTÉ\u3000'.encode(), b'STRASSE')
    assert match('\u00a0Straẞe;\u2003ÉTÉ\u3000'.encode(), 'été'.encode())
    assert not match(b'Bad\xff; next', b'Bad\xfe')
    if check_all_folds:
        for code in range(1, 0x110000):
            original = chr(code)
            folded = original.casefold()
            if original != folded:
                assert match(original.encode(), folded.encode()), hex(code)

    for years, genre, composer in itertools.product((False, True), repeat=3):
        bounds = (1980, 1989) if years else (0, 0)
        filters = b'Alternative Rock' if genre else b'', b'Rainy Day Radio' if composer else b''
        assert station(*bounds, *filters, 1980, b'alternative rock', names)
        assert station(*bounds, *filters, 1989, b'alternative rock', names)
        assert bool(station(*bounds, *filters, 1990, b'alternative rock', names)) is not years
        assert bool(station(*bounds, *filters, 0, b'alternative rock', names)) is not years
        assert bool(station(*bounds, *filters, 1986, None, names)) is not genre
        assert bool(station(*bounds, *filters, 1986, b'alt', names)) is not genre
        assert bool(station(*bounds, *filters, 1986, b'alternative rock', None)) is not composer
        assert bool(station(*bounds, *filters, 1986, b'alternative rock', b'Rainy Day Radio Extended')) is not composer
    assert not station(1980, 1989, b'rock', b'Rainy Day Radio', 1990, b'rock', names)
    assert dll.read_count() == 0
    assert not station(1980, 1989, b'rock', b'Rainy Day Radio', 1986, b'jazz', names)
    assert dll.read_count() == 1
    assert station(0, 1989, b'', b'Solo', 1989, None, b'Solo')
    assert station(1989, 0, b'', b'Solo', 2000, None, b'Solo')
    assert dll.name_for(0, 0, b'', b'Rainy Day Radio') == b'Rainy Day Radio'
    assert dll.name_for(0, 0, b'Pop', b'') == b'Pop FM'
    assert dll.name_for(1980, 1989, b'Pop', b'Solo') == b'Solo / Pop 1980-1989'
    name = dll.name_for(1980, 1989, ('É' * 40).encode(), ('街' * 30).encode()).decode()
    assert name.endswith(' 1980-1989') and '/' in name and len(name.encode()) <= 32

    def pick(values, row):
        return dll.labels_for((ctypes.c_char_p * len(values))(*values), len(values), row)

    assert pick([b'<Untagged>', names, b'Solo', b' SOLO; Night drive FM',
                 'Straẞe; STRASSE'.encode()], 2) == b'Melancholy FM'
    assert dll.label_menu().splitlines() == [b'Melancholy FM', b'Night Drive FM',
                                             b'Rainy Day Radio', b'Solo', 'Straẞe'.encode()]
    assert pick([names] * 10000 + [b'Unique'], 5) == b'Unique' and not dll.menu_full()
    pick([f'Long station name {i:04d}'.encode() for i in range(6000)], 2)
    assert 1000 < dll.menu_count() < 4096 and dll.menu_full()


if __name__ == '__main__':
    subprocess.run([sys.executable, str(ROOT / 'tools/sync-station-code.py'), '--check'], check=True)
    version = CASEFOLD_VERSION.search((ROOT / EDITIONS[0]).read_text(encoding='utf-8')).group(1)
    check_all_folds = version == unicodedata.unidata_version
    if not check_all_folds:
        print(f'Running fixed case-folding fixtures (host Unicode {unicodedata.unidata_version}, tables {version}).')
    with tempfile.TemporaryDirectory() as temp:
        for i, edition in enumerate(EDITIONS):
            folder = Path(temp) / str(i)
            folder.mkdir()
            dll = load_edition(ROOT / edition, folder)
            verify(dll, check_all_folds)
            # Windows will not let TemporaryDirectory remove a loaded DLL.
            if os.name == 'nt':
                import _ctypes
                _ctypes.FreeLibrary(dll._handle)
            print(f'{edition}: all station and picker tests passed')
