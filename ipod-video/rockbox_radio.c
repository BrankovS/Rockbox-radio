/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "plugin.h"

#define BATCH_SIZE 24
#define MAX_DELAY 30
#define RADIO_DIR PLUGIN_APPS_DATA_DIR "/rockbox-radio"
#define CONFIG_PATH RADIO_DIR "/settings"
#define STATIONS_PATH RADIO_DIR "/stations"
#define CATALOG_PATH RADIO_DIR "/catalog.tmp"
#define STATION_NAME_SIZE 33
#define CUSTOM_STATIONS 8
#define TRACK_AVAILABLE (1u << 15)
#define MENU_ROWS 8
#define HEADER LCD_RGBPACK(12, 21, 20)
#define BLACK LCD_RGBPACK(5, 12, 11)
#define GREEN LCD_RGBPACK(130, 239, 164)
#define AMBER LCD_RGBPACK(255, 184, 86)
#define PALE LCD_RGBPACK(223, 240, 217)
#define DIM LCD_RGBPACK(121, 159, 145)
#define LINE LCD_RGBPACK(39, 76, 61)

enum band {
    RANDOM_FM, ERA_70, ERA_80, ERA_90, ERA_00, ERA_10, NINETIES,
    FIRST_CUSTOM, BAND_COUNT = FIRST_CUSTOM + CUSTOM_STATIONS
};
enum radio_screen {
    RADIO, STATIONS, ERAS, SETTINGS, MANAGE, STATION_TYPE, EDIT, NAME_OPTIONS,
    EDIT_YEAR, CONFIRM_DELETE
};
enum menu_item { ERA_GROUP = BAND_COUNT, OPEN_SETTINGS, MANAGE_STATIONS, EXIT_RADIO, ADD_STATION };
enum edit_item { EDIT_NAME, FROM_YEAR, TO_YEAR, GENRE, COMPOSER, VISIBLE, SAVE_STATION, RESET_DELETE };
enum station_type { EDIT_EXISTING, YEARS, GENRE_ONLY, YEARS_AND_GENRE = YEARS | GENRE_ONLY };
enum name_option { USE_SUGGESTION, OWN_NAME };
enum setting {
    SURPRISE, DELAY_MIN, DELAY_MAX, RANDOM_POSITION, REMEMBER, FULL_CYCLE,
    DIFFERENT_ARTIST, SAVED_BAND, SAVED_ERA, SETTING_COUNT
};

static const char *const era_label[] = {"1970s", "1980s", "1990s", "2000s", "2010s"};
static const char *const edit_label[] = {
    "Name", "From year", "To year", "Genre", "Composer", "Show in tuner"
};
static const char *const station_type_label[] = {"Years", "Genre", "Years + Genre"};
static const char *const setting_label[] = {
    "Surprise Start", "Minimum delay", "Maximum delay", "Random position",
    "Remember last station", "Repeat after full cycle", "Separate same artist"
};
static const char *const queue_files[] = {"queue-a.m3u8", "queue-b.m3u8"};
static const uint8_t defaults[] = {1, 0, 8, 0, 1, 1, 1, RANDOM_FM, ERA_90};
static uint8_t settings[SETTING_COUNT];

struct station {
    uint16_t from, to;
    bool visible;
    char name[STATION_NAME_SIZE];
    char genre[TAGCACHE_BUFSZ];
    char composer[TAGCACHE_BUFSZ];
};

struct library_track {
    uint32_t offset;
    uint32_t artist;
    uint16_t bands;
    uint16_t played;
};

struct station_queue {
    uint16_t track[BATCH_SIZE];
    int length;
    int next;
    int last;
    int failed_batches;
};

static struct station_queue queues[BAND_COUNT];
static struct station stations[BAND_COUNT], draft;
static uint16_t stale_bands;
static struct library_track *library;
static uint16_t *candidates;
static unsigned int capacity, library_count;
static int catalog = -1;
static struct tagcache_search search;
static struct mp3entry probe;
static bool catalog_ready;
static bool usb;
static bool dirty;
static bool repeat_overridden;
static int saved_repeat;
static int active = -1;
static int pending = -1;
static bool pending_surprise;
static long tune_deadline;
static long play_deadline;
static bool batch_has_played;
static int position;
static enum radio_screen screen;
static int selected;
static int menu_items[BAND_COUNT + 4], menu_count;
static int edit_band, year_value, year_place;
static enum station_type station_type;
static const char *message;
static long message_until;
static uint32_t random_state;
static char path[MAX_PATH];
static char title[MAX_PATH], artist[MAX_PATH], album[MAX_PATH], now_path[MAX_PATH];
static unsigned long elapsed, duration;
static int year;
static long track_since;

static bool is_era(int band)
{
    return band >= ERA_70 && band <= ERA_10;
}

static void default_station(int band, struct station *station)
{
    rb->memset(station, 0, sizeof(*station));
    if (band >= FIRST_CUSTOM)
        return;

    station->visible = true;
    if (is_era(band))
    {
        station->from = 1970 + 10 * (band - ERA_70);
        station->to = station->from + 9;
        rb->strlcpy(station->name, era_label[band - ERA_70], sizeof(station->name));
    }
    else
    {
        if (band == NINETIES)
        {
            station->from = 1990;
            station->to = 2009;
        }
        rb->strlcpy(station->name, band == NINETIES ? "90s & 00s FM" : "RANDOM FM",
                    sizeof(station->name));
    }
}

static bool same_filters(const struct station *a, const struct station *b)
{
    return a->from == b->from && a->to == b->to &&
           !rb->strcasecmp(a->genre, b->genre) && !rb->strcasecmp(a->composer, b->composer);
}

static bool valid_years(const struct station *station)
{
    return station->from <= 9999 && station->to <= 9999 &&
           (!station->from || !station->to || station->from <= station->to);
}

static bool visible_station(int band)
{
    return band >= 0 && band < BAND_COUNT && stations[band].name[0] && stations[band].visible;
}

static int preferred_station(void)
{
    if (settings[REMEMBER] && visible_station(settings[SAVED_BAND]))
        return settings[SAVED_BAND];
    for (int band = 0; band < BAND_COUNT; ++band)
        if (visible_station(band))
            return band;
    return -1;
}

static void load_stations(void)
{
    /* Each record is five fixed bytes followed by the three text fields. */
    char magic[4];
    int fd = rb->open(STATIONS_PATH, O_RDONLY);
    bool ok = fd >= 0 && rb->read(fd, magic, sizeof(magic)) == sizeof(magic) &&
              !rb->memcmp(magic, "RBS1", sizeof(magic));

    for (int band = 0; band < BAND_COUNT; ++band)
    {
        struct station *station = &stations[band];
        default_station(band, station);
        if (!ok)
            continue;

        uint8_t data[5];
        ok = rb->read(fd, data, sizeof(data)) == sizeof(data) &&
             rb->read(fd, draft.name, sizeof(draft.name)) == sizeof(draft.name) &&
             rb->read(fd, draft.genre, sizeof(draft.genre)) == sizeof(draft.genre) &&
             rb->read(fd, draft.composer, sizeof(draft.composer)) == sizeof(draft.composer);
        if (!ok)
            continue;
        draft.from = data[0] | (data[1] << 8);
        draft.to = data[2] | (data[3] << 8);
        draft.visible = data[4] != 0;
        if (!rb->memchr(draft.name, '\0', sizeof(draft.name)) ||
            !rb->memchr(draft.genre, '\0', sizeof(draft.genre)) ||
            !rb->memchr(draft.composer, '\0', sizeof(draft.composer)) ||
            !valid_years(&draft) || (!draft.name[0] && band < FIRST_CUSTOM))
            continue;
        if (draft.name[0] && (band >= FIRST_CUSTOM || !same_filters(station, &draft)))
            stale_bands |= 1u << band;
        *station = draft;
    }
    if (fd >= 0)
        rb->close(fd);
}

static bool save_stations(int changed, const struct station *replacement)
{
    int fd = rb->open(STATIONS_PATH ".tmp", O_CREAT | O_TRUNC | O_WRONLY, 0666);
    if (fd < 0)
        return false;
    bool ok = rb->write(fd, "RBS1", 4) == 4;
    for (int band = 0; ok && band < BAND_COUNT; ++band)
    {
        const struct station *station = band == changed ? replacement : &stations[band];
        uint8_t data[] = {station->from, station->from >> 8,
                          station->to, station->to >> 8, station->visible};
        ok = rb->write(fd, data, sizeof(data)) == sizeof(data) &&
             rb->write(fd, station->name, sizeof(station->name)) == sizeof(station->name) &&
             rb->write(fd, station->genre, sizeof(station->genre)) == sizeof(station->genre) &&
             rb->write(fd, station->composer, sizeof(station->composer)) == sizeof(station->composer);
    }
    if (rb->close(fd) < 0)
        ok = false;
    if (ok && rb->rename(STATIONS_PATH ".tmp", STATIONS_PATH) == 0)
        return true;
    rb->remove(STATIONS_PATH ".tmp");
    return false;
}

static uint32_t random_number(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static unsigned int pick(unsigned int count)
{
    return random_number() % count;
}

static void load_settings(void)
{
    uint8_t data[4 + SETTING_COUNT];
    rb->memcpy(settings, defaults, sizeof(settings));
    int fd = rb->open(CONFIG_PATH, O_RDONLY);

    if (fd < 0)
        return;
    ssize_t size = rb->read(fd, data, sizeof(data));
    rb->close(fd);
    if (size != sizeof(data) || rb->memcmp(data, "RBR1", 4))
        return;

    for (int i = 0; i < SETTING_COUNT; ++i)
    {
        int value = data[4 + i];
        if (i == DELAY_MIN || i == DELAY_MAX)
            settings[i] = MIN(value, MAX_DELAY);
        else if (i == SAVED_BAND && value < BAND_COUNT)
            settings[i] = value;
        else if (i == SAVED_ERA && value >= ERA_70 && value <= ERA_10)
            settings[i] = value;
        else if (i < SAVED_BAND && value <= 1)
            settings[i] = value;
    }
    settings[DELAY_MAX] = MAX(settings[DELAY_MAX], settings[DELAY_MIN]);
}

static bool save_settings(void)
{
    if (!dirty)
        return true;
    uint8_t data[4 + SETTING_COUNT];
    rb->memcpy(data, "RBR1", 4);
    rb->memcpy(data + 4, settings, sizeof(settings));

    int fd = rb->open(CONFIG_PATH ".tmp", O_CREAT | O_TRUNC | O_WRONLY, 0666);
    if (fd < 0)
        return false;
    bool ok = rb->write(fd, data, sizeof(data)) == sizeof(data);
    if (rb->close(fd) < 0)
        ok = false;
    if (ok && rb->rename(CONFIG_PATH ".tmp", CONFIG_PATH) == 0)
    {
        dirty = false;
        return true;
    }
    rb->remove(CONFIG_PATH ".tmp");
    return false;
}

static void notice(const char *text)
{
    message = text;
    message_until = *rb->current_tick + 5 * HZ;
}

static void restore_repeat(void)
{
    if (repeat_overridden)
    {
        rb->global_settings->repeat_mode = saved_repeat;
        repeat_overridden = false;
    }
}

static void flush_radio(void *unused)
{
    (void)unused;
    save_settings();
    restore_repeat();
    if (catalog >= 0)
    {
        rb->close(catalog);
        catalog = -1;
        rb->remove(CATALOG_PATH);
    }
}

static void handle_usb(long button)
{
    usb = rb->default_event_handler_ex(button, flush_radio, NULL)
        == SYS_USB_CONNECTED;
}

static void label(int x, int y, unsigned color, const char *str)
{
    rb->lcd_set_foreground(color);
    rb->lcd_putsxy(x, y, str);
}

static void rule(int y)
{
    rb->lcd_set_foreground(LINE);
    rb->lcd_hline(16, 303, y);
}

static void frame(const char *heading)
{
    rb->lcd_set_viewport(NULL);
    rb->lcd_set_drawmode(DRMODE_SOLID);
    rb->lcd_setfont(FONT_SYSFIXED);
    rb->lcd_set_background(BLACK);
    rb->lcd_clear_display();
    rb->lcd_set_foreground(HEADER);
    rb->lcd_fillrect(0, 0, LCD_WIDTH, 31);
    label(16, 11, GREEN, "ROCKBOX RADIO");
    label(208, 11, DIM, heading);
    rule(31);
    rule(216);
}

static void draw_tuning(const char *status, unsigned int indexed)
{
    unsigned int phase = (unsigned long)*rb->current_tick / (HZ / 12);
    char count[40];
    frame("TUNER");
    label(24, 63, GREEN, stations[pending].name);
    label(24, 110, AMBER, status);
    if (indexed)
    {
        rb->snprintf(count, sizeof(count), "%u tracks read", indexed);
        label(24, 126, PALE, count);
    }
    int marker = phase % 38;
    for (int i = 0; i < 38; ++i)
    {
        rb->lcd_set_foreground(i == marker ? AMBER : i % 5 == 0 ? GREEN : LINE);
        rb->lcd_fillrect(24 + 7 * i, 151, 2, i % 5 == 0 ? 18 : 11);
    }
    label(16, 224, DIM, "MENU  Cancel");
    rb->lcd_update();
}

static uint32_t artist_key(const char *tag)
{
    if (!tag[0] || !rb->strcmp(tag, UNTAGGED))
        return 0;

    uint32_t key = 2166136261u;
    while (*tag)
    {
        unsigned char c = *tag++;
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        key = (key ^ c) * 16777619u;
    }
    return key ? key : 1;
}

static uint16_t track_bands(long release_year)
{
    uint16_t bands = TRACK_AVAILABLE | 1u << RANDOM_FM;
    if (release_year >= 1970 && release_year <= 2019)
        bands |= 1u << (ERA_70 + (release_year - 1970) / 10);
    if (release_year >= 1990 && release_year <= 2009)
        bands |= 1u << NINETIES;
    return bands;
}

static bool catalog_filename(const char *filename, size_t size)
{
    return filename[0] == '/' && size <= MAX_PATH &&
           !rb->strchr(filename, '\n') && !rb->strchr(filename, '\r');
}

static bool tag_matches(int tag, const char *value, char *text)
{
    return !value[0] ||
           (rb->tagcache_retrieve(&search, search.idx_id, tag, text, TAGCACHE_BUFSZ) &&
            rb->strcmp(text, UNTAGGED) && !rb->strcasecmp(text, value));
}

static bool station_matches(const struct station *station, long release_year, char *tag)
{
    if ((station->from || station->to) &&
        (release_year <= 0 || (station->from && release_year < station->from) ||
                              (station->to && release_year > station->to)))
        return false;
    return tag_matches(tag_genre, station->genre, tag) &&
           tag_matches(tag_composer, station->composer, tag);
}

static long indexing_event(long *refresh, const char *status, unsigned int count)
{
    if (!TIME_AFTER(*rb->current_tick, *refresh))
        return BUTTON_NONE;
    *refresh = *rb->current_tick + HZ / 8;
    rb->yield();
    if (pending < 0)
        return BUTTON_NONE;
    draw_tuning(status, count);
    long button = rb->button_get(false);
    return button == BUTTON_MENU || button == SYS_USB_CONNECTED ? button : BUTTON_NONE;
}

static void discard_catalog(void)
{
    if (catalog >= 0)
        rb->close(catalog);
    catalog = -1;
    rb->remove(CATALOG_PATH);
    library_count = 0;
}

static bool build_catalog(void)
{
    char filename[TAGCACHE_BUFSZ], tag[TAGCACHE_BUFSZ];
    uint32_t offset = 0;
    uint16_t tune_mask = stale_bands & (1u << pending);
    bool ok = true;

    if (catalog_ready)
        return true;
    if (!rb->tagcache_search(&search, tag_filename))
    {
        rb->tagcache_search_finish(&search);
        notice("Initialize or update Rockbox's Database");
        return false;
    }

    catalog = rb->open(CATALOG_PATH, O_CREAT | O_TRUNC | O_RDWR, 0666);
    if (catalog < 0)
    {
        rb->tagcache_search_finish(&search);
        notice("Could not write radio data");
        return false;
    }

    long refresh = *rb->current_tick;
    while (rb->tagcache_get_next(&search, filename, sizeof(filename)))
    {
        long event = indexing_event(&refresh, "INDEXING TRACKS", library_count);
        if (event)
        {
            rb->tagcache_search_finish(&search);
            discard_catalog();
            if (event == SYS_USB_CONNECTED)
                handle_usb(event);
            return false;
        }

        size_t size = rb->strlen(filename) + 1;
        if (!catalog_filename(filename, size))
            continue;
        if (library_count == capacity)
        {
            notice("Library exceeds the radio's index capacity");
            ok = false;
            break;
        }

        long release_year = rb->tagcache_get_numeric(&search, tag_year);
        bool tagged = rb->tagcache_retrieve(&search, search.idx_id, tag_artist,
                                           tag, sizeof(tag));
        uint32_t key = tagged ? artist_key(tag) : 0;
        uint16_t bands = track_bands(release_year);
        if (tune_mask)
        {
            bands &= ~tune_mask;
            if (station_matches(&stations[pending], release_year, tag))
                bands |= tune_mask;
        }
        if (rb->write(catalog, filename, size) != (ssize_t)size)
        {
            notice("Could not write radio catalog");
            ok = false;
            break;
        }
        library[library_count++] = (struct library_track) {offset, key, bands, 0};
        offset += size;
    }
    rb->tagcache_search_finish(&search);

    if (!ok || !library_count)
    {
        if (ok)
            notice("No music found in Rockbox's Database");
        discard_catalog();
        return false;
    }
    catalog_ready = true;
    stale_bands &= ~tune_mask;
    return true;
}

static bool read_path(int track)
{
    off_t offset = library[track].offset;
    if (rb->lseek(catalog, offset, SEEK_SET) != offset)
        return false;
    ssize_t count = rb->read(catalog, path, sizeof(path));
    return count > 0 && rb->memchr(path, '\0', count) != NULL;
}

static bool refresh_station(int band)
{
    const struct station *station = &stations[band];
    uint16_t mask = 1u << band;
    if (!station->from && !station->to && !station->genre[0] && !station->composer[0])
    {
        for (unsigned int i = 0; i < library_count; ++i)
            candidates[i] = 1;
    }
    else
    {
        if (!rb->tagcache_search(&search, tag_filename))
        {
            rb->tagcache_search_finish(&search);
            notice("Rockbox Database unavailable");
            return false;
        }

        char filename[TAGCACHE_BUFSZ], tag[TAGCACHE_BUFSZ];
        unsigned int i = 0;
        bool matches_catalog = true;
        long refresh = *rb->current_tick;
        while (rb->tagcache_get_next(&search, filename, sizeof(filename)))
        {
            long event = indexing_event(&refresh, "MATCHING STATION", i);
            if (event)
            {
                rb->tagcache_search_finish(&search);
                if (event == SYS_USB_CONNECTED)
                    handle_usb(event);
                return false;
            }
            if (!catalog_filename(filename, rb->strlen(filename) + 1))
                continue;

            /* A Database update may change the order or number of entries.
               Keep the old station queue if this is a different snapshot. */
            if (i == library_count || !read_path(i) || rb->strcmp(path, filename))
            {
                matches_catalog = false;
                break;
            }

            long release_year = rb->tagcache_get_numeric(&search, tag_year);
            candidates[i++] = station_matches(station, release_year, tag);
        }
        rb->tagcache_search_finish(&search);
        if (!matches_catalog || i != library_count)
        {
            notice("Database changed. Reopen Rockbox Radio.");
            return false;
        }
    }

    for (unsigned int i = 0; i < library_count; ++i)
    {
        library[i].bands &= ~mask;
        if (candidates[i] && (library[i].bands & TRACK_AVAILABLE))
            library[i].bands |= mask;
        library[i].played &= ~mask;
    }
    stale_bands &= ~mask;
    queues[band] = (struct station_queue) {.last = -1};
    return true;
}

static unsigned int collect(uint16_t mask, bool reset)
{
    unsigned int count = 0;
    for (unsigned int i = 0; i < library_count; ++i)
    {
        if (reset)
            library[i].played &= ~mask;
        if ((library[i].bands & mask) && !(library[i].played & mask))
            candidates[count++] = i;
    }
    return count;
}

static unsigned int candidate_at(unsigned int count, int last)
{
    unsigned int start = pick(count);
    if (last < 0 || count == 1)
        return start;

    uint32_t previous = settings[DIFFERENT_ARTIST] ? library[last].artist : 0;
    if (candidates[start] != last &&
        (!previous || library[candidates[start]].artist != previous))
        return start;

    unsigned int fallback = start, preferred = start;
    unsigned int alternatives = 0, different = 0;
    for (unsigned int pos = 0; pos < count; ++pos)
    {
        int track = candidates[pos];
        if (track == last)
            continue;
        if (pick(++alternatives) == 0)
            fallback = pos;
        if ((!previous || library[track].artist != previous) &&
            pick(++different) == 0)
            preferred = pos;
    }
    return different ? preferred : fallback;
}

static bool fill_queue(int band)
{
    struct station_queue *queue = &queues[band];
    uint16_t mask = 1u << band;
    queue->length = queue->next = 0;
    int last = queue->last;
    int limit = MIN(BATCH_SIZE, rb->global_settings->max_files_in_playlist);
    bool reset = !settings[FULL_CYCLE];

    for (;;)
    {
        unsigned int count = collect(mask, reset);
        while (count && queue->length < limit)
        {
            unsigned int pos = candidate_at(count, last);
            int track = candidates[pos];
            candidates[pos] = candidates[--count];

            if (!read_path(track) || !rb->file_exists(path))
            {
                library[track].bands = 0;
                continue;
            }
            queue->track[queue->length++] = track;
            library[track].played |= mask;
            last = track;
        }
        if (queue->length || reset)
            return queue->length > 0;
        reset = true;
    }
}

static void remember_position(void)
{
    if (active >= 0 && position >= 0)
    {
        struct station_queue *queue = &queues[active];
        queue->last = queue->track[position];
        queue->next = position + 1;
    }
}

static void clear_track(void)
{
    now_path[0] = '\0';
    elapsed = duration = 0;
    year = 0;
}

static unsigned long random_elapsed(int track)
{
    if (!settings[RANDOM_POSITION] || !read_path(track))
        return 0;
    int fd = rb->open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    bool valid = rb->get_metadata(&probe, fd, path);
    rb->close(fd);
    if (!valid || probe.length < 10000)
        return 0;

    /* Resume by time. Keep at least 10% at each end and avoid overflow. */
    return (probe.length / 100) * (10 + pick(81));
}

static void start_at(int index, unsigned long start)
{
    position = index;
    clear_track();
    play_deadline = *rb->current_tick + 8 * HZ;
    rb->playlist_start(index, start, 0);
}

static bool start_queue(int band, bool surprise)
{
    struct station_queue *queue = &queues[band];
    unsigned long start = 0;
    if (queue->next >= queue->length && !fill_queue(band))
    {
        notice("No playable tracks match this station");
        return false;
    }

    /* Write to the file the core is not using. Its current playlist may
       still be playing after a previous Radio session. */
    const struct playlist_info *current = rb->playlist_get_current();
    const char *file = queue_files[0];
    if (!rb->strcmp(current->filename, RADIO_DIR "/queue-a.m3u8"))
        file = queue_files[1];

    char list_path[MAX_PATH];
    rb->snprintf(list_path, sizeof(list_path), RADIO_DIR "/%s", file);
    int fd = rb->open(list_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
    {
        notice("Could not write the radio queue");
        return false;
    }

    bool ok = true;
    for (int i = 0; i < queue->length; ++i)
    {
        if (!read_path(queue->track[i]))
        {
            ok = false;
            break;
        }
        size_t length = rb->strlen(path);
        path[length++] = '\n';
        if (rb->write(fd, path, length) != (ssize_t)length)
        {
            ok = false;
            break;
        }
    }
    if (rb->close(fd) < 0)
        ok = false;
    if (!ok)
    {
        notice("Could not write the radio queue");
        return false;
    }
    if (surprise)
        start = random_elapsed(queue->track[queue->next]);

    rb->audio_stop();
    if (!repeat_overridden)
    {
        saved_repeat = rb->global_settings->repeat_mode;
        repeat_overridden = true;
        rb->global_settings->repeat_mode = REPEAT_OFF;
    }
    if (rb->playlist_create(RADIO_DIR, file) < 0 ||
        rb->playlist_amount() != queue->length)
    {
        active = -1;
        clear_track();
        restore_repeat();
        notice("Rockbox could not load the radio queue");
        return false;
    }

    active = band;
    batch_has_played = false;
    message = NULL;
    start_at(queue->next, start);
    return true;
}

static bool load_queue(int band, bool surprise)
{
    uint16_t mask = 1u << band;
    if (!(stale_bands & mask))
        return start_queue(band, surprise);

    struct station_queue previous = queues[band];
    if (!refresh_station(band))
        return false;
    if (start_queue(band, surprise))
        return true;
    if (active == band)
    {
        /* A failed retune leaves the current Rockbox playlist running. */
        queues[band] = previous;
        stale_bands |= mask;
    }
    return false;
}

static void begin_tune(int band, bool surprise)
{
    screen = RADIO;
    if (band < 0)
    {
        notice("Show a station in Manage Stations");
        return;
    }
    pending = band;
    pending_surprise = surprise;
    unsigned int delay = surprise ? settings[DELAY_MIN] +
        pick(settings[DELAY_MAX] - settings[DELAY_MIN] + 1) : 0;
    tune_deadline = *rb->current_tick + delay * HZ;
    message = NULL;
}

static void tune(void)
{
    draw_tuning(catalog_ready ? "TUNING" : "INDEXING TRACKS", 0);
    if (!build_catalog())
    {
        pending = -1;
        return;
    }
    if (TIME_BEFORE(*rb->current_tick, tune_deadline))
        return;

    int band = pending;
    if (band == active && !(stale_bands & (1u << band)))
    {
        pending = -1;
        return;
    }
    if (is_era(band))
    {
        settings[SAVED_ERA] = band;
        dirty = true;
    }
    remember_position();
    queues[band].failed_batches = 0;
    if (load_queue(band, pending_surprise))
    {
        settings[SAVED_BAND] = band;
        dirty = true;
    }
    pending = -1;
    if (!save_settings())
        notice("Could not save radio settings");
}

static const char *track_basename(const char *name)
{
    const char *slash = rb->strrchr(name, '/');
    return slash ? slash + 1 : name;
}

static const char *tag_or(const char *value, const char *fallback)
{
    return value && *value ? value : fallback;
}

static void capture_track(void)
{
    struct mp3entry *id3 = rb->audio_current_track();
    if (!id3 || !id3->path[0])
        return;

    struct station_queue *queue = &queues[active];
    int index = rb->playlist_get_display_index() - 1;
    if (index < 0 || index >= queue->length)
        return;
    if (index != position || rb->strcmp(now_path, id3->path))
    {
        position = index;
        rb->strlcpy(now_path, id3->path, sizeof(now_path));
        rb->strlcpy(title, tag_or(id3->title, track_basename(now_path)), sizeof(title));
        rb->strlcpy(artist, tag_or(id3->artist, "Unknown artist"), sizeof(artist));
        rb->strlcpy(album, tag_or(id3->album, "Unknown album"), sizeof(album));
        year = id3->year;
        track_since = *rb->current_tick;
    }
    elapsed = id3->elapsed;
    duration = id3->length;
    batch_has_played = true;
    queue->failed_batches = 0;
}

static void leave_station(const char *reason)
{
    active = -1;
    clear_track();
    restore_repeat();
    if (reason)
        notice(reason);
}

static void advance_batch(void)
{
    int band = active;
    struct station_queue *queue = &queues[band];
    remember_position();
    queue->next = queue->length;
    if (!load_queue(band, false))
        leave_station(NULL);
}

static void poll_audio(void)
{
    if (active < 0)
        return;

    int status = rb->audio_status();
    if (status & AUDIO_STATUS_PLAY)
    {
        capture_track();
        if (now_path[0] || (status & AUDIO_STATUS_PAUSE) ||
            TIME_BEFORE(*rb->current_tick, play_deadline))
            return;
    }
    else if (TIME_BEFORE(*rb->current_tick, play_deadline) && !now_path[0])
        return;

    struct station_queue *queue = &queues[active];
    int index = rb->playlist_get_display_index() - 1;
    position = MAX(position, MIN(index, queue->length - 1));
    if (position + 1 < queue->length)
    {
        start_at(position + 1, 0);
        return;
    }
    if (!batch_has_played && ++queue->failed_batches >= 2)
    {
        rb->audio_stop();
        queue->next = queue->length;
        leave_station("Rockbox could not play this station's tracks");
        return;
    }
    advance_batch();
}

static void draw_track(int y, unsigned color, const char *value)
{
    struct viewport vp;
    rb->viewport_set_defaults(&vp, SCREEN_MAIN);
    vp.x = 24;
    vp.y = y;
    vp.width = 272;
    vp.height = 12;
    vp.font = FONT_SYSFIXED;
    vp.drawmode = DRMODE_SOLID;
    vp.fg_pattern = color;
    vp.bg_pattern = BLACK;
    rb->lcd_set_viewport(&vp);
    int width;
    rb->lcd_getstringsize(value, &width, NULL);
    int offset = 0;
    long age = *rb->current_tick - track_since;
    if (width > vp.width && age > HZ)
    {
        int end = width - vp.width;
        offset = ((age - HZ) / (HZ / 16)) % (2 * end + 32);
        offset = MIN(offset, MAX(0, 2 * end + 32 - offset));
        offset = MIN(offset, end);
    }
    rb->lcd_putsxy(-offset, 0, value);
    rb->lcd_set_viewport(NULL);
}

static void draw_radio(void)
{
    int band = active >= 0 ? active : preferred_station();
    bool paused = active >= 0 && (rb->audio_status() & AUDIO_STATUS_PAUSE);
    bool playing = active >= 0 && now_path[0] && !paused;
    char frequency[16];
    if (band >= FIRST_CUSTOM)
        rb->snprintf(frequency, sizeof(frequency), "%d.3 MHz", 93 + band - FIRST_CUSTOM);
    else
        rb->strlcpy(frequency, band == RANDOM_FM ? "87.9 MHz" : band == NINETIES ?
                    "99.9 MHz" : "93.5 MHz", sizeof(frequency));
    frame("FM RECEIVER");
    rb->lcd_set_foreground(HEADER);
    rb->lcd_fillrect(16, 42, 288, 39);
    label(24, 48, GREEN, band >= 0 ? stations[band].name : "NO STATION");
    if (band >= 0)
        label(24, 63, DIM, is_era(band) ? "CUSTOM ERA FM" : frequency);
    label(238, 48, AMBER, playing ? "ON AIR" : paused ? "PAUSED" :
          active >= 0 ? "LOADING" : "STANDBY");
    if (is_era(band))
        label(238, 63, DIM, frequency);

    if (message)
    {
        label(24, 101, AMBER, message);
        if (active < 0)
            label(24, 120, DIM, "SELECT to choose a station");
    }
    else if (now_path[0])
    {
        label(24, 91, DIM, "NOW PLAYING");
        draw_track(105, PALE, title);
        draw_track(120, GREEN, artist);
        draw_track(135, DIM, album);
    }
    else
    {
        label(24, 101, DIM, active >= 0 ? "Waiting for audio..." : "SELECT to choose a station");
    }

    unsigned int phase = (unsigned long)*rb->current_tick / (HZ / 12);
    for (int i = 0; i < 24; ++i)
    {
        int h = playing ? 3 + ((phase * (i % 3 + 1) + i * i) % 12) : 1;
        rb->lcd_set_foreground(i % 6 == 5 ? AMBER : playing ? GREEN : LINE);
        rb->lcd_fillrect(24 + i * 11, 171 - h, 7, h);
    }
    rb->lcd_set_foreground(LINE);
    rb->lcd_fillrect(24, 180, 264, 2);
    if (duration)
    {
        char time[52];
        unsigned long seconds = elapsed / 1000, total = duration / 1000;
        unsigned long part = duration / 264 + 1;
        rb->lcd_set_foreground(GREEN);
        rb->lcd_fillrect(24, 180, MIN(264ul, elapsed / part), 2);
        rb->snprintf(time, sizeof(time), "%lu:%02lu / %lu:%02lu",
                     seconds / 60, seconds % 60, total / 60, total % 60);
        label(24, 189, DIM, time);
        if (year > 0)
        {
            rb->snprintf(time, sizeof(time), "%d", year);
            label(264, 189, DIM, time);
        }
    }
    label(16, 205, DIM, "PLAY  Pause / Resume");
    label(16, 224, DIM, "<< Restart  >> Next  SELECT Stations  MENU Exit");
    rb->lcd_update();
}

static bool has_text(const char *text)
{
    while (*text == ' ' || *text == '\t')
        ++text;
    return *text != '\0';
}

static void suggest_name(char *name)
{
    char years[20] = "";
    if (draft.from && draft.to && draft.from != draft.to)
        rb->snprintf(years, sizeof(years), "%u-%u", (unsigned)draft.from, (unsigned)draft.to);
    else if (draft.from && draft.to)
        rb->snprintf(years, sizeof(years), "%u", (unsigned)draft.from);
    else if (draft.from)
        rb->snprintf(years, sizeof(years), "From %u", (unsigned)draft.from);
    else if (draft.to)
        rb->snprintf(years, sizeof(years), "Through %u", (unsigned)draft.to);

    const char *tag = draft.genre[0] ? draft.genre : draft.composer;
    const char *base = tag[0] ? tag : years[0] ? years : "Library";
    char suffix[25];
    if (tag[0] && years[0])
        rb->snprintf(suffix, sizeof(suffix), " %s FM", years);
    else
        rb->strlcpy(suffix, " FM", sizeof(suffix));
    size_t max_base = STATION_NAME_SIZE - 1 - rb->strlen(suffix);
    size_t bytes = MIN(max_base, rb->strlen(base));
    /* Leave room for the years and FM without cutting a UTF-8 character in half. */
    while (bytes && ((unsigned char)base[bytes] & 0xc0) == 0x80)
        --bytes;
    rb->memcpy(name, base, bytes);
    rb->strlcpy(name + bytes, suffix, STATION_NAME_SIZE - bytes);
}

static void open_menu(enum radio_screen view, int focus)
{
    screen = view;
    menu_count = 0;
    if (view == STATIONS)
    {
        if (visible_station(RANDOM_FM))
            menu_items[menu_count++] = RANDOM_FM;
        for (int band = ERA_70; band <= ERA_10; ++band)
            if (visible_station(band))
            {
                menu_items[menu_count++] = ERA_GROUP;
                break;
            }
        for (int band = NINETIES; band < BAND_COUNT; ++band)
            if (visible_station(band))
                menu_items[menu_count++] = band;
        menu_items[menu_count++] = OPEN_SETTINGS;
        menu_items[menu_count++] = MANAGE_STATIONS;
        menu_items[menu_count++] = EXIT_RADIO;
        if (is_era(focus))
            focus = ERA_GROUP;
    }
    else if (view == ERAS)
    {
        for (int band = ERA_70; band <= ERA_10; ++band)
            if (visible_station(band))
                menu_items[menu_count++] = band;
    }
    else if (view == MANAGE)
    {
        menu_items[menu_count++] = ADD_STATION;
        for (int band = 0; band < BAND_COUNT; ++band)
            if (stations[band].name[0])
                menu_items[menu_count++] = band;
    }
    else if (view == STATION_TYPE)
    {
        for (int type = YEARS; type <= YEARS_AND_GENRE; ++type)
            menu_items[menu_count++] = type;
    }
    else if (view == NAME_OPTIONS)
    {
        menu_items[menu_count++] = USE_SUGGESTION;
        menu_items[menu_count++] = OWN_NAME;
    }
    else if (view == EDIT && station_type != EDIT_EXISTING)
    {
        if (station_type & YEARS)
        {
            menu_items[menu_count++] = FROM_YEAR;
            menu_items[menu_count++] = TO_YEAR;
        }
        if (station_type & GENRE_ONLY)
            menu_items[menu_count++] = GENRE;
        menu_items[menu_count++] = EDIT_NAME;
        menu_items[menu_count++] = VISIBLE;
        menu_items[menu_count++] = SAVE_STATION;
    }
    else
    {
        int count = view == EDIT ? RESET_DELETE + 1 : SAVED_BAND;
        for (int i = 0; i < count; ++i)
            menu_items[menu_count++] = i;
    }
    selected = 0;
    for (int i = 0; i < menu_count; ++i)
        if (menu_items[i] == focus)
            selected = i;
}

static const char *menu_text(int item)
{
    switch (item)
    {
    case ERA_GROUP: return "CUSTOM ERA FM";
    case OPEN_SETTINGS: return "Settings";
    case MANAGE_STATIONS: return "Manage Stations";
    case EXIT_RADIO: return "Exit radio";
    case ADD_STATION: return "New station";
    default: return stations[item].name;
    }
}

static void menu_value(int x, int y, const char *value, bool highlighted)
{
    struct viewport vp;
    rb->viewport_set_defaults(&vp, SCREEN_MAIN);
    vp.x = x;
    vp.y = y;
    vp.width = 298 - x;
    vp.height = 12;
    vp.font = FONT_SYSFIXED;
    vp.drawmode = DRMODE_SOLID;
    vp.fg_pattern = highlighted ? AMBER : DIM;
    vp.bg_pattern = highlighted ? HEADER : BLACK;
    rb->lcd_set_viewport(&vp);
    rb->lcd_putsxy(0, 0, value);
    rb->lcd_set_viewport(NULL);
}

static void draw_menu(void)
{
    frame(screen == SETTINGS ? "SETTINGS" : screen == MANAGE ? "MANAGE STATIONS" :
          screen == EDIT ? (station_type == EDIT_EXISTING ? "EDIT STATION" : "NEW STATION") :
          screen == STATION_TYPE ? "STATION TYPE" : screen == NAME_OPTIONS ? "STATION NAME" :
          screen == ERAS ? "CUSTOM ERA FM" : "STATIONS");
    char suggestion[STATION_NAME_SIZE];
    if (screen == EDIT || screen == NAME_OPTIONS)
        suggest_name(suggestion);

    int first = MAX(0, selected - MENU_ROWS + 1);
    for (int i = first; i < menu_count && i < first + MENU_ROWS; ++i)
    {
        int item = menu_items[i];
        int y = 40 + 20 * (i - first);
        bool highlighted = i == selected;
        unsigned color = highlighted ? AMBER : PALE;
        if (highlighted)
        {
            rb->lcd_set_foreground(HEADER);
            rb->lcd_fillrect(16, y, 288, 18);
            rb->lcd_set_foreground(AMBER);
            rb->lcd_fillrect(16, y, 2, 18);
        }

        const char *text, *value = NULL;
        char number[16];
        int value_x = 228;
        if (screen == SETTINGS)
        {
            text = setting_label[item];
            if (item == DELAY_MIN || item == DELAY_MAX)
            {
                rb->snprintf(number, sizeof(number), "%u sec", (unsigned)settings[item]);
                value = number;
            }
            else
                value = settings[item] ? "ON" : "OFF";
        }
        else if (screen == EDIT)
        {
            value_x = 120;
            text = item <= VISIBLE ? edit_label[item] : item == SAVE_STATION ? "Save station" :
                   edit_band < FIRST_CUSTOM ? "Restore preset defaults" : "Delete station";
            switch (item)
            {
            case EDIT_NAME:
                value = draft.name[0] ? draft.name : draft.from || draft.to || draft.genre[0] ||
                        draft.composer[0] ? suggestion : "Automatic";
                break;
            case FROM_YEAR:
            case TO_YEAR:
            {
                unsigned bound = item == FROM_YEAR ? draft.from : draft.to;
                rb->snprintf(number, sizeof(number), "%u", bound);
                value = bound ? number : "Any";
                break;
            }
            case GENRE: value = draft.genre[0] ? draft.genre : "Any"; break;
            case COMPOSER: value = draft.composer[0] ? draft.composer : "Any"; break;
            case VISIBLE: value = draft.visible ? "Yes" : "No"; break;
            }
        }
        else if (screen == STATION_TYPE)
            text = station_type_label[item - YEARS];
        else if (screen == NAME_OPTIONS)
            text = item == USE_SUGGESTION ? "Use suggestion" : "Enter my own";
        else
        {
            text = menu_text(item);
            if (screen == MANAGE && item < BAND_COUNT)
                value = stations[item].visible ? "Shown" : "Hidden";
        }
        label(26, y + 5, color, text);
        if (value)
            menu_value(value_x, y + 5, value, highlighted);
    }
    if (screen == NAME_OPTIONS)
    {
        label(26, 101, DIM, "Suggested name");
        label(26, 116, GREEN, suggestion);
    }
    if (menu_count > MENU_ROWS)
    {
        int height = 158 * MENU_ROWS / menu_count;
        int offset = (158 - height) * first / (menu_count - MENU_ROWS);
        rb->lcd_set_foreground(LINE);
        rb->lcd_fillrect(307, 40, 2, 158);
        rb->lcd_set_foreground(DIM);
        rb->lcd_fillrect(307, 40 + offset, 2, height);
    }
    if (message)
        label(16, 204, AMBER, message);
    label(16, 224, DIM, screen == SETTINGS ? "WHEEL Move   << / >> Adjust   MENU Back" :
                                            "WHEEL Move   SELECT Choose   MENU Back");
    rb->lcd_update();
}

static void draw_editor_prompt(void)
{
    if (screen == EDIT_YEAR)
    {
        int item = menu_items[selected];
        char digits[5];
        rb->snprintf(digits, sizeof(digits), "%04d", year_value);
        frame(item == FROM_YEAR ? "FROM YEAR" : "TO YEAR");
        for (int i = 0; i < 4; ++i)
        {
            char digit[] = {digits[i], '\0'};
            int x = 102 + 36 * i;
            bool highlighted = i == year_place;
            if (highlighted)
            {
                rb->lcd_set_foreground(HEADER);
                rb->lcd_fillrect(x - 9, 94, 24, 24);
            }
            label(x, 101, highlighted ? AMBER : PALE, digit);
        }
        label(24, 137, DIM, "0000 means no year limit");
        label(16, 205, DIM, "WHEEL Change digit    << / >> Move");
        label(16, 224, DIM, "SELECT Set year      MENU Cancel");
    }
    else
    {
        frame("DELETE STATION");
        label(24, 74, AMBER, stations[edit_band].name);
        label(24, 100, PALE, "Delete this station?");
        label(16, 224, DIM, "SELECT Delete        MENU Cancel");
    }
    rb->lcd_update();
}

static void edit_station(int band)
{
    bool new_station = band == ADD_STATION;
    if (new_station)
    {
        for (band = FIRST_CUSTOM; band < BAND_COUNT; ++band)
            if (!stations[band].name[0])
                break;
        if (band == BAND_COUNT)
        {
            notice("No free custom station slots");
            return;
        }
        default_station(band, &draft);
        draft.visible = true;
    }
    else
        draft = stations[band];

    edit_band = band;
    station_type = EDIT_EXISTING;
    message = NULL;
    if (new_station)
        open_menu(STATION_TYPE, YEARS);
    else
        open_menu(EDIT, EDIT_NAME);
}

static void choose_station_type(enum station_type type)
{
    station_type = type;
    if (!(type & YEARS))
        draft.from = draft.to = 0;
    if (!(type & GENRE_ONLY))
        draft.genre[0] = '\0';
    open_menu(EDIT, type & YEARS ? FROM_YEAR : GENRE);
}

static void choose_name(int item)
{
    if (item == USE_SUGGESTION)
        draft.name[0] = '\0';
    else
    {
        char name[STATION_NAME_SIZE];
        rb->strlcpy(name, draft.name, sizeof(name));
        if (rb->kbd_input(name, sizeof(name), NULL) != 0)
            return;
        if (!has_text(name))
        {
            notice("Enter a station name");
            return;
        }
        rb->strlcpy(draft.name, name, sizeof(draft.name));
    }
    message = NULL;
    open_menu(EDIT, EDIT_NAME);
}

static void enter_text(char *value, size_t size)
{
    char text[TAGCACHE_BUFSZ];
    rb->strlcpy(text, value, size);
    if (rb->kbd_input(text, size, NULL) == 0)
        rb->strlcpy(value, text, size);
}

static const char *tag_choice(int item, void *data, char *buffer, size_t size)
{
    (void)data;
    (void)buffer;
    (void)size;
    if (item == 0)
        return "Any";
    if (item == 1)
        return "Type a tag...";
    return (char *)candidates + candidates[item - 2];
}

static int tag_picker_event(int action, struct gui_synclist *list)
{
    (void)list;
    if (action == ACTION_STD_MENU)
        return ACTION_STD_CANCEL;
    if (action != SYS_USB_CONNECTED)
        return action;
    handle_usb(action);
    return ACTION_STD_CANCEL;
}

static void edit_tag(int tag, char *value)
{
    /* The list owns the candidate scratch buffer until it closes. */
    char text[TAGCACHE_BUFSZ];
    char *storage = (char *)candidates;
    size_t tail = MIN(capacity * sizeof(*candidates), UINT16_MAX);
    int count = 0, focus = value[0] ? 1 : 0;
    if (rb->tagcache_search(&search, tag))
    {
        while (rb->tagcache_get_next(&search, text, sizeof(text)))
        {
            if (!text[0] || !rb->strcmp(text, UNTAGGED))
                continue;
            size_t length = rb->strlen(text) + 1;
            if (length + (count + 1) * sizeof(*candidates) > tail)
                break;
            tail -= length;
            rb->memcpy(storage + tail, text, length);
            candidates[count++] = tail;
            if (!rb->strcasecmp(value, text))
                focus = count + 1;
        }
    }
    rb->tagcache_search_finish(&search);

    struct simplelist_info info;
    rb->simplelist_info_init(&info, tag == tag_genre ? "Genre" : "Composer", count + 2, NULL);
    info.selection = focus;
    info.get_name = tag_choice;
    info.action_callback = tag_picker_event;
    info.hide_theme = true;
    if (rb->simplelist_show_list(&info))
    {
        usb = true;
        flush_radio(NULL);
    }
    if (usb || info.selection < 0)
        return;
    if (info.selection == 0)
        value[0] = '\0';
    else if (info.selection == 1)
        enter_text(value, TAGCACHE_BUFSZ);
    else
        rb->strlcpy(value, tag_choice(info.selection, NULL, NULL, 0), TAGCACHE_BUFSZ);
}

static void finish_station_edit(bool deleting)
{
    bool automatic_name = false;
    if (!deleting)
    {
        if (!valid_years(&draft))
        {
            notice("From year must be before or equal to To year");
            return;
        }
        if ((station_type & YEARS) && !draft.from && !draft.to)
        {
            notice("Set at least one year");
            return;
        }
        if ((station_type & GENRE_ONLY) && !has_text(draft.genre))
        {
            notice("Choose or enter a genre");
            return;
        }
        automatic_name = !draft.name[0];
        if (automatic_name)
            suggest_name(draft.name);
    }
    struct station *station = &stations[edit_band];
    const struct station empty = {0};
    const struct station *replacement = deleting ? &empty : &draft;
    if (!save_stations(edit_band, replacement))
    {
        if (automatic_name)
            draft.name[0] = '\0';
        screen = EDIT;
        notice("Could not save station changes");
        return;
    }
    if (deleting || !station->name[0] || !same_filters(station, &draft))
        stale_bands |= 1u << edit_band;
    *station = *replacement;

    if (deleting)
    {
        queues[edit_band] = (struct station_queue) {.last = -1};
        if (active == edit_band)
        {
            rb->audio_stop();
            leave_station(NULL);
        }
        if (settings[SAVED_BAND] == edit_band)
        {
            settings[SAVED_BAND] = RANDOM_FM;
            dirty = true;
            save_settings();
        }
    }
    open_menu(MANAGE, deleting ? ADD_STATION : edit_band);
    notice(deleting ? "Station deleted" : "Station saved");
}

static void edit_action(int item)
{
    switch (item)
    {
    case EDIT_NAME:
        message = NULL;
        open_menu(NAME_OPTIONS, draft.name[0] ? OWN_NAME : USE_SUGGESTION);
        break;
    case FROM_YEAR:
    case TO_YEAR:
        year_value = item == FROM_YEAR ? draft.from : draft.to;
        year_place = 0;
        screen = EDIT_YEAR;
        break;
    case GENRE: edit_tag(tag_genre, draft.genre); break;
    case COMPOSER: edit_tag(tag_composer, draft.composer); break;
    case VISIBLE: draft.visible = !draft.visible; break;
    case SAVE_STATION: finish_station_edit(false); break;
    case RESET_DELETE:
        if (edit_band < FIRST_CUSTOM)
        {
            default_station(edit_band, &draft);
            notice("Select Save station to restore this preset");
        }
        else
            screen = CONFIRM_DELETE;
        break;
    }
}

static void change_setting(int delta)
{
    int index = selected;
    if (index == DELAY_MIN || index == DELAY_MAX)
    {
        settings[index] = MIN(MAX((int)settings[index] + delta, 0), MAX_DELAY);
        if (settings[DELAY_MIN] > settings[DELAY_MAX])
            settings[index == DELAY_MIN ? DELAY_MAX : DELAY_MIN] = settings[index];
    }
    else
        settings[index] ^= 1;
    dirty = true;
}

static bool input(long button)
{
    if (pending >= 0)
    {
        if (button == BUTTON_MENU)
            pending = -1;
        return true;
    }
    if (screen == RADIO)
    {
        switch (button)
        {
        case BUTTON_MENU:
            return false;
        case BUTTON_SELECT:
            open_menu(STATIONS, active >= 0 ? active : RANDOM_FM);
            message = NULL;
            break;
        case BUTTON_PLAY:
            if (active < 0)
                begin_tune(preferred_station(), false);
            else if (rb->audio_status() & AUDIO_STATUS_PAUSE)
                rb->audio_resume();
            else
                rb->audio_pause();
            break;
        case BUTTON_LEFT:
            if (active >= 0 && now_path[0])
                rb->audio_ff_rewind(0);
            break;
        case BUTTON_RIGHT:
            if (active >= 0)
            {
                if (position + 1 < queues[active].length)
                    start_at(position + 1, 0);
                else
                    advance_batch();
            }
            break;
        }
        return true;
    }

    int item = menu_items[selected];
    long key = button & ~BUTTON_REPEAT;
    if (screen == EDIT_YEAR)
    {
        static const int place_value[] = {1000, 100, 10, 1};
        if (key == BUTTON_SCROLL_FWD || key == BUTTON_SCROLL_BACK)
        {
            int place = place_value[year_place];
            int digit = year_value / place % 10;
            year_value += ((digit + (key == BUTTON_SCROLL_FWD ? 1 : 9)) % 10 - digit) * place;
        }
        else if (button == BUTTON_LEFT || button == BUTTON_RIGHT)
            year_place = (year_place + (button == BUTTON_RIGHT ? 1 : 3)) % 4;
        else if (button == BUTTON_SELECT || button == BUTTON_MENU)
        {
            if (button == BUTTON_SELECT)
            {
                if (item == FROM_YEAR)
                    draft.from = year_value;
                else
                    draft.to = year_value;
                message = NULL;
            }
            screen = EDIT;
        }
        return true;
    }
    if (screen == CONFIRM_DELETE)
    {
        if (button == BUTTON_SELECT)
            finish_station_edit(true);
        else if (button == BUTTON_MENU)
            screen = EDIT;
        return true;
    }

    if (key == BUTTON_SCROLL_FWD)
        selected = (selected + 1) % menu_count;
    else if (key == BUTTON_SCROLL_BACK)
        selected = (selected + menu_count - 1) % menu_count;
    else if (button == BUTTON_MENU)
    {
        message = NULL;
        if (screen == SETTINGS)
        {
            if (!save_settings())
                notice("Could not save radio settings");
            open_menu(STATIONS, OPEN_SETTINGS);
        }
        else if (screen == ERAS)
            open_menu(STATIONS, ERA_GROUP);
        else if (screen == MANAGE)
            open_menu(STATIONS, MANAGE_STATIONS);
        else if (screen == STATION_TYPE)
            open_menu(MANAGE, ADD_STATION);
        else if (screen == NAME_OPTIONS)
            open_menu(EDIT, EDIT_NAME);
        else if (screen == EDIT)
        {
            if (station_type == EDIT_EXISTING)
                open_menu(MANAGE, edit_band);
            else
                open_menu(STATION_TYPE, station_type);
        }
        else
            screen = RADIO;
    }
    else if (screen == SETTINGS && (button == BUTTON_SELECT ||
             key == BUTTON_LEFT || key == BUTTON_RIGHT))
        change_setting(key == BUTTON_LEFT ? -1 : 1);
    else if (button == BUTTON_SELECT)
    {
        if (screen == MANAGE)
            edit_station(item);
        else if (screen == STATION_TYPE)
            choose_station_type(item);
        else if (screen == EDIT)
            edit_action(item);
        else if (screen == NAME_OPTIONS)
            choose_name(item);
        else if (item < BAND_COUNT)
            begin_tune(item, false);
        else if (item == ERA_GROUP)
            open_menu(ERAS, settings[SAVED_ERA]);
        else if (item == OPEN_SETTINGS)
            open_menu(SETTINGS, 0);
        else if (item == MANAGE_STATIONS)
            open_menu(MANAGE, ADD_STATION);
        else if (item == EXIT_RADIO)
            return false;
    }
    return true;
}

enum plugin_status plugin_start(const void *parameter)
{
    (void)parameter;
    size_t bytes = 0;
    library = rb->plugin_get_buffer(&bytes);
    capacity = MIN(bytes / (sizeof(*library) + sizeof(*candidates)), 65535u);
    if (!library || !capacity)
    {
        rb->splash(2 * HZ, "No memory for Rockbox Radio");
        return PLUGIN_ERROR;
    }
    candidates = (uint16_t *)(library + capacity);
    for (int band = 0; band < BAND_COUNT; ++band)
        queues[band].last = -1;
    random_state = (uint32_t)*rb->current_tick ^ 0xa8b4135fu;
    if (!random_state)
        random_state = 1;

    rb->mkdir(PLUGIN_APPS_DATA_DIR);
    rb->mkdir(RADIO_DIR);
    load_settings();
    load_stations();
    rb->lcd_set_backdrop(NULL);

    int station = preferred_station();
    if (settings[SURPRISE] && station >= 0)
        begin_tune(station, true);

    while (!usb)
    {
        poll_audio();
        if (message && TIME_AFTER(*rb->current_tick, message_until))
            message = NULL;

        if (pending >= 0)
            tune();
        else if (screen == RADIO)
            draw_radio();
        else if (screen == EDIT_YEAR || screen == CONFIRM_DELETE)
            draw_editor_prompt();
        else
            draw_menu();
        if (usb)
            break;

        long button = rb->button_get_w_tmo(HZ / 12);
        if (button == SYS_USB_CONNECTED)
            handle_usb(button);
        else if (button == SYS_POWEROFF || button == SYS_REBOOT)
        {
            save_settings();
            if (rb->default_event_handler(button) == button)
                break;
        }
        else if (button & SYS_EVENT)
            rb->default_event_handler(button);
        else if (!input(button))
            break;
    }

    restore_repeat();
    if (catalog >= 0)
        discard_catalog();
    if (!usb && !save_settings())
        rb->splash(HZ, "Could not save radio settings");
    return usb ? PLUGIN_USB_CONNECTED : PLUGIN_OK;
}
