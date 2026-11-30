/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Plain Rockbox controls for targets with the music database. */
#include "plugin.h"

#define BATCH_SIZE 24
#define MAX_DELAY 30
#define RADIO_DIR PLUGIN_APPS_DATA_DIR "/rockbox-radio-lite"
#define CONFIG_PATH RADIO_DIR "/settings"
#define STATIONS_PATH RADIO_DIR "/stations"
#define CATALOG_PATH RADIO_DIR "/catalog.tmp"
#define STATION_NAME_SIZE 33
#define CUSTOM_STATIONS 8
#define TRACK_AVAILABLE (1u << 15)
enum band {
    RANDOM_FM, ERA_70, ERA_80, ERA_90, ERA_00, ERA_10, NINETIES,
    FIRST_CUSTOM, BAND_COUNT = FIRST_CUSTOM + CUSTOM_STATIONS
};
enum radio_screen {
    RADIO, TUNER, STATIONS, ERAS, SETTINGS, MANAGE, STATION_TYPE, EDIT, NAME_OPTIONS, CONFIRM_DELETE
};
enum menu_item {
    ERA_GROUP = BAND_COUNT, CHOOSE_STATION, PLAY_PAUSE, SKIP_TRACK, RESTART_TRACK,
    NOW_PLAYING, OPEN_TUNER, OPEN_SETTINGS, MANAGE_STATIONS, EXIT_RADIO,
    ADD_STATION, CANCEL_DELETE, DELETE_STATION
};
enum edit_item { EDIT_NAME, FROM_YEAR, TO_YEAR, GENRE, COMPOSER, VISIBLE, SAVE_STATION, RESET_DELETE };
enum station_type { EDIT_EXISTING, YEARS, GENRE_ONLY, YEARS_AND_GENRE = YEARS | GENRE_ONLY };
enum name_option { USE_SUGGESTION, OWN_NAME };
enum setting {
    SURPRISE, DELAY_MIN, DELAY_MAX, RANDOM_POSITION, REMEMBER, FULL_CYCLE,
    DIFFERENT_ARTIST, SAVED_BAND, SAVED_ERA, RETRO_TUNER, SETTING_COUNT
};

static const char *const era_label[] = {"1970s", "1980s", "1990s", "2000s", "2010s"};
static const char *const edit_label[] = {
    "Name", "From year", "To year", "Genre", "Composer", "Show in tuner"
};
static const char *const station_type_label[] = {"Years", "Genre", "Years + Genre"};
static const char *const setting_label[] = {
    "Surprise Start", "Minimum delay", "Maximum delay", "Random position",
    "Remember last station", "Repeat after full cycle", "Separate same artist",
    [RETRO_TUNER] = "Open retro tuner"
};
static const char *const queue_files[] = {"queue-a.m3u8", "queue-b.m3u8"};
static const uint8_t defaults[] = {1, 0, 8, 0, 1, 1, 1, RANDOM_FM, ERA_90, 0};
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
static int edit_band;
static enum station_type station_type;
static struct gui_synclist menu;
static bool menu_dirty;

static void open_menu(enum radio_screen view, int focus);

static uint32_t random_state;
static char path[MAX_PATH];
static char title[MAX_PATH], artist[MAX_PATH], album[MAX_PATH], now_path[MAX_PATH];
static unsigned long elapsed, duration;
static int track_year;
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
    /* Earlier Lite builds used the same format without the final tuner flag. */
    if ((size != sizeof(data) && size != sizeof(data) - 1) || rb->memcmp(data, "RBR1", 4))
        return;

    for (int i = 0; i < size - 4; ++i)
    {
        int value = data[4 + i];
        if (i == DELAY_MIN || i == DELAY_MAX)
            settings[i] = MIN(value, MAX_DELAY);
        else if (i == SAVED_BAND && value < BAND_COUNT)
            settings[i] = value;
        else if (i == SAVED_ERA && value >= ERA_70 && value <= ERA_10)
            settings[i] = value;
        else if ((i < SAVED_BAND || i == RETRO_TUNER) && value <= 1)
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
    rb->splash(HZ, text);
    menu_dirty = true;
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

static bool back_action(int action)
{
    return action == ACTION_STD_CANCEL || action == ACTION_STD_MENU;
}

static void draw_tuning(const char *status, unsigned int indexed)
{
    if (indexed)
        rb->splashf(0, "%s (%u)", status, indexed);
    else
        rb->splashf(0, "%s: %s", status, stations[pending].name);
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
        return ACTION_NONE;
    *refresh = *rb->current_tick + HZ / 8;
    rb->yield();
    if (pending < 0)
        return ACTION_NONE;
    draw_tuning(status, count);
    int action = rb->get_action(CONTEXT_LIST, TIMEOUT_NOBLOCK);
    return back_action(action) || action == SYS_USB_CONNECTED ? action : ACTION_NONE;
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
        long event = indexing_event(&refresh, "Indexing tracks", library_count);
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
            long event = indexing_event(&refresh, "Matching station", i);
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
    track_year = 0;
    menu_dirty = true;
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
    open_menu(RADIO, CHOOSE_STATION);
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
}

static void tune(void)
{
    draw_tuning(catalog_ready ? "Tuning" : "Indexing tracks", 0);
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
        if (settings[RETRO_TUNER])
            screen = TUNER;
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
        if (settings[RETRO_TUNER])
            screen = TUNER;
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
        track_year = id3->year;
        track_since = *rb->current_tick;
        menu_dirty = true;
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

#ifdef HAVE_LCD_COLOR
enum tuner_tone {
    TUNER_BG = LCD_RGBPACK(5, 12, 11), TUNER_PANEL = LCD_RGBPACK(12, 21, 20),
    TUNER_GREEN = LCD_RGBPACK(130, 239, 164), TUNER_AMBER = LCD_RGBPACK(255, 184, 86),
    TUNER_PALE = LCD_RGBPACK(223, 240, 217), TUNER_DIM = LCD_RGBPACK(121, 159, 145),
    TUNER_LINE = LCD_RGBPACK(39, 76, 61),
};
#else
enum tuner_tone { TUNER_BG, TUNER_PANEL, TUNER_GREEN, TUNER_AMBER, TUNER_PALE, TUNER_DIM, TUNER_LINE };
#endif

static void tuner_color(enum tuner_tone tone)
{
#ifdef HAVE_LCD_COLOR
    rb->lcd_set_foreground(tone);
#else
    (void)tone;
#endif
}

static void tuner_text(struct viewport *view, int x, int y, int width, int height,
                       enum tuner_tone tone, const char *text, bool scroll)
{
    struct viewport line = *view;
    line.x = x;
    line.y = y;
    line.width = width;
    line.height = height;
    line.drawmode = DRMODE_FG;
    rb->lcd_set_viewport(&line);
    tuner_color(tone);
    int offset = 0;
    if (scroll)
    {
        int text_width;
        rb->lcd_getstringsize(text, &text_width, NULL);
        if (text_width > width)
        {
            int overflow = text_width - width;
            long age = *rb->current_tick - track_since;
            int phase = MAX(0, age - HZ) / MAX(1, HZ / 16) % (2 * overflow + 24);
            offset = MIN(overflow, MIN(phase, 2 * overflow + 24 - phase));
        }
    }
    rb->lcd_putsxy(-offset, 0, text);
    rb->lcd_set_viewport(view);
}

static void draw_tuner(void)
{
    struct screen *display = rb->screens[SCREEN_MAIN];
    int w = display->getwidth(), h = display->getheight();
    struct viewport view;
    rb->viewport_set_defaults(&view, SCREEN_MAIN);
    view.x = view.y = 0;
    view.width = w;
    view.height = h;
    view.font = FONT_SYSFIXED;
    view.drawmode = DRMODE_SOLID;
#ifdef HAVE_LCD_COLOR
    view.bg_pattern = TUNER_BG;
#endif
    struct viewport *previous = rb->lcd_set_viewport(&view);
    int unit, line;
    rb->lcd_getstringsize("M", &unit, &line);
    bool wide = w >= 34 * unit && h >= 16 * line;
    int margin = MAX(2, w / (wide ? 20 : 32));
    int inner = w - 2 * margin;
    int band = active >= 0 ? active : preferred_station();
    bool paused = active >= 0 && (rb->audio_status() & AUDIO_STATUS_PAUSE);
    bool playing = active >= 0 && now_path[0] && !paused;
    const char *status = playing ? "ON AIR" : paused ? "PAUSED" : active >= 0 ? "LOADING" : "STANDBY";
    const char *station = band >= 0 ? stations[band].name : "NO STATION";
    rb->lcd_clear_display();

    int header = wide ? h * 13 / 100 : line + 3;
    int station_y = wide ? h / 5 : header + 2;
    int station_width = wide ? inner - 10 * unit : inner;
#ifdef HAVE_LCD_COLOR
    tuner_color(TUNER_PANEL);
    rb->lcd_fillrect(0, 0, w, header);
    if (wide)
        rb->lcd_fillrect(margin, h * 17 / 100, inner, h * 17 / 100);
#endif
    tuner_text(&view, margin, (header - line) / 2, inner, line, TUNER_GREEN,
               wide ? "ROCKBOX RADIO" : "RADIO LITE", false);
    int status_x = w - margin - 10 * unit;
    if (wide)
        tuner_text(&view, w - margin - 11 * unit, (header - line) / 2, 11 * unit,
                   line, TUNER_DIM, "FM RECEIVER", false);
    else if (inner >= 18 * unit)
        tuner_text(&view, w - margin - 7 * unit, (header - line) / 2, 7 * unit,
                   line, TUNER_AMBER, status, false);
    tuner_color(TUNER_LINE);
    rb->lcd_hline(margin, w - margin - 1, header);
    tuner_text(&view, margin, station_y, station_width, line, TUNER_GREEN, station, true);
    if (wide)
    {
        const char *frequency = band == RANDOM_FM ? "87.9 MHz" : band == NINETIES ? "99.9 MHz" :
                                is_era(band) ? "93.5 MHz" : "FM";
        tuner_text(&view, margin, station_y + 2 * line, station_width, line, TUNER_DIM, frequency, false);
        tuner_text(&view, status_x, station_y, 10 * unit, line, TUNER_AMBER, status, false);
    }

    int track_y = wide ? h * 43 / 100 : station_y + line + 2;
    int gap = wide ? line + line / 2 : line;
    if (wide)
        tuner_text(&view, margin, track_y - 2 * line, inner, line, TUNER_DIM, "NOW PLAYING", false);
    if (track_y + line <= h)
        tuner_text(&view, margin, track_y, inner, line, TUNER_PALE,
                   now_path[0] ? title : "Waiting for audio", true);
    if (now_path[0] && track_y + gap + line <= h)
        tuner_text(&view, margin, track_y + gap, inner, line, TUNER_GREEN, artist, true);
    if (now_path[0] && wide)
        tuner_text(&view, margin, track_y + 2 * gap, inner, line, TUNER_DIM, album, true);

    int progress_y = wide ? h * 75 / 100 : h - line - 5;
    if (wide)
    {
        int bars = MAX(1, inner / (unit + 4));
        int step = inner / bars;
        unsigned phase = (unsigned long)*rb->current_tick / MAX(1, HZ / 12);
        for (int i = 0; i < bars; ++i)
        {
            int level = playing ? 3 + (phase * (i % 3 + 1) + i * i) % (line + 3) : 1;
            tuner_color(i % 6 == 5 ? TUNER_AMBER : playing ? TUNER_GREEN : TUNER_LINE);
            rb->lcd_fillrect(margin + i * step, progress_y - line - level, step - 3, level);
        }
    }
    if (progress_y >= track_y + gap + line)
    {
        tuner_color(TUNER_LINE);
        rb->lcd_hline(margin, w - margin - 1, progress_y);
        if (duration)
        {
            unsigned long part = duration / inner + 1;
            tuner_color(TUNER_GREEN);
            rb->lcd_fillrect(margin, progress_y - 1, MIN((unsigned long)inner, elapsed / part), 2);
        }
    }
    if (wide && duration)
    {
        char time[40];
        unsigned long seconds = elapsed / 1000, total = duration / 1000;
        rb->snprintf(time, sizeof(time), "%lu:%02lu / %lu:%02lu", seconds / 60, seconds % 60,
                     total / 60, total % 60);
        tuner_text(&view, margin, progress_y + line, inner, line, TUNER_DIM, time, false);
        if (track_year > 0)
        {
            rb->snprintf(time, sizeof(time), "%d", track_year);
            tuner_text(&view, w - margin - 5 * unit, progress_y + line, 5 * unit, line, TUNER_DIM, time, false);
        }
    }
    if (h - line - 2 >= track_y + gap + line)
        tuner_text(&view, margin, h - line - 2, inner, line, TUNER_DIM, "Select: controls", false);
    rb->lcd_update();
    rb->lcd_set_viewport(previous);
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
    menu_dirty = true;
    if (view == RADIO)
    {
        const int rows[] = {CHOOSE_STATION, PLAY_PAUSE, NOW_PLAYING, SKIP_TRACK, RESTART_TRACK,
                            MANAGE_STATIONS, OPEN_SETTINGS, OPEN_TUNER, EXIT_RADIO};
        rb->memcpy(menu_items, rows, sizeof(rows));
        menu_count = ARRAYLEN(rows);
    }
    else if (view == STATIONS)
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
    else if (view == CONFIRM_DELETE)
    {
        menu_items[menu_count++] = CANCEL_DELETE;
        menu_items[menu_count++] = DELETE_STATION;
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
        if (view == SETTINGS)
            menu_items[menu_count++] = RETRO_TUNER;
    }
    selected = 0;
    for (int i = 0; i < menu_count; ++i)
        if (menu_items[i] == focus)
            selected = i;
}

static const char *menu_heading(void)
{
    switch (screen)
    {
    case RADIO: return active >= 0 ? stations[active].name : "Rockbox Radio Lite";
    case TUNER: return "Retro tuner";
    case STATIONS: return "Stations";
    case ERAS: return "Custom Era FM";
    case SETTINGS: return "Settings";
    case MANAGE: return "Manage Stations";
    case STATION_TYPE: return "Station type";
    case EDIT: return station_type == EDIT_EXISTING ? "Edit station" : "New station";
    case NAME_OPTIONS: return "Station name";
    case CONFIRM_DELETE: return "Delete station?";
    }
    return "Rockbox Radio Lite";
}

static const char *edit_row(int item, char *buffer, size_t size)
{
    switch (item)
    {
    case EDIT_NAME:
    {
        char suggestion[STATION_NAME_SIZE];
        if (!draft.name[0])
            suggest_name(suggestion);
        rb->snprintf(buffer, size, "%s: %s", edit_label[item],
                     draft.name[0] ? draft.name : suggestion);
        break;
    }
    case FROM_YEAR:
    case TO_YEAR:
    {
        unsigned bound = item == FROM_YEAR ? draft.from : draft.to;
        if (bound)
            rb->snprintf(buffer, size, "%s: %u", edit_label[item], bound);
        else
            rb->snprintf(buffer, size, "%s: Any", edit_label[item]);
        break;
    }
    case GENRE:
    case COMPOSER:
    {
        const char *value = item == GENRE ? draft.genre : draft.composer;
        rb->snprintf(buffer, size, "%s: %s", edit_label[item], value[0] ? value : "Any");
        break;
    }
    case VISIBLE:
        rb->snprintf(buffer, size, "%s: %s", edit_label[item], draft.visible ? "Yes" : "No");
        break;
    case SAVE_STATION: return "Save station";
    case RESET_DELETE: return edit_band < FIRST_CUSTOM ? "Restore preset defaults" : "Delete station";
    }
    return buffer;
}

static const char *menu_row(int row, void *unused, char *buffer, size_t size)
{
    (void)unused;
    int item = menu_items[row];
    switch (screen)
    {
    case SETTINGS:
        if (item == DELAY_MIN || item == DELAY_MAX)
            rb->snprintf(buffer, size, "%s: %u s", setting_label[item], (unsigned)settings[item]);
        else
            rb->snprintf(buffer, size, "%s: %s", setting_label[item], settings[item] ? "On" : "Off");
        return buffer;
    case EDIT: return edit_row(item, buffer, size);
    case STATION_TYPE: return station_type_label[item - YEARS];
    case NAME_OPTIONS:
    {
        if (item == OWN_NAME)
            return "Enter my own";
        char suggestion[STATION_NAME_SIZE];
        suggest_name(suggestion);
        rb->snprintf(buffer, size, "Use %s", suggestion);
        return buffer;
    }
    case MANAGE:
        if (item == ADD_STATION)
            return "New station";
        if (stations[item].visible)
            return stations[item].name;
        rb->snprintf(buffer, size, "%s (hidden)", stations[item].name);
        return buffer;
    default:
        break;
    }

    switch (item)
    {
    case CHOOSE_STATION: return "Stations";
    case PLAY_PAUSE:
        if (active < 0)
            return "Play";
        return rb->audio_status() & AUDIO_STATUS_PAUSE ? "Resume" : "Pause";
    case SKIP_TRACK: return "Next track";
    case RESTART_TRACK: return "Restart track";
    case NOW_PLAYING:
        if (!now_path[0])
            return active < 0 ? "No track playing" : "Waiting for audio";
        rb->snprintf(buffer, size, "%s - %s", title, artist);
        return buffer;
    case ERA_GROUP: return "Custom Era FM";
    case MANAGE_STATIONS: return "Manage Stations";
    case OPEN_SETTINGS: return "Settings";
    case OPEN_TUNER: return "Retro tuner";
    case EXIT_RADIO: return "Exit";
    case CANCEL_DELETE: return "Keep station";
    case DELETE_STATION: return stations[edit_band].name;
    default: return stations[item].name;
    }
}

static void draw_menu(void)
{
    rb->gui_synclist_init(&menu, menu_row, NULL, false, 1, NULL);
    rb->gui_synclist_set_title(&menu, menu_heading(), Icon_NOICON);
    rb->gui_synclist_set_nb_items(&menu, menu_count);
    rb->gui_synclist_select_item(&menu, selected);
    rb->gui_synclist_draw(&menu);
    menu_dirty = false;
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
    if (back_action(action))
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
        open_menu(EDIT, SAVE_STATION);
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

static void edit_year(int item)
{
    static unsigned short digits[] = {5, '0', '1', '2', '3', '4', 5, '5', '6', '7', '8', '9', 0xFEFF};
    uint16_t *bound = item == FROM_YEAR ? &draft.from : &draft.to;
    char text[5] = "";
    if (*bound)
        rb->snprintf(text, sizeof(text), "%u", (unsigned)*bound);
    if (rb->kbd_input(text, sizeof(text), digits) != 0)
        return;

    unsigned value = 0;
    for (const char *p = text; *p; ++p)
    {
        if (*p < '0' || *p > '9')
        {
            notice("Enter a four-digit year or leave it empty");
            return;
        }
        value = value * 10 + (*p - '0');
    }
    *bound = value;
}

static void edit_action(int item)
{
    switch (item)
    {
    case EDIT_NAME:
        open_menu(NAME_OPTIONS, draft.name[0] ? OWN_NAME : USE_SUGGESTION);
        break;
    case FROM_YEAR:
    case TO_YEAR:
        edit_year(item);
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
            open_menu(CONFIRM_DELETE, CANCEL_DELETE);
        break;
    }
}

static void change_setting(int item)
{
    if (item == DELAY_MIN || item == DELAY_MAX)
    {
        int value = settings[item];
        if (rb->set_int(setting_label[item], "s", UNIT_SEC, &value, NULL, 1, 0, MAX_DELAY, NULL))
        {
            usb = true;
            flush_radio(NULL);
            return;
        }
        settings[item] = value;
        if (settings[DELAY_MIN] > settings[DELAY_MAX])
            settings[item == DELAY_MIN ? DELAY_MAX : DELAY_MIN] = value;
    }
    else
        settings[item] ^= 1;
    dirty = true;
}

static bool main_menu_action(int item)
{
    switch (item)
    {
    case CHOOSE_STATION:
        open_menu(STATIONS, active);
        if (!menu_count)
            notice("Show a station in Manage Stations");
        break;
    case PLAY_PAUSE:
        if (active < 0)
            begin_tune(preferred_station(), false);
        else if (rb->audio_status() & AUDIO_STATUS_PAUSE)
            rb->audio_resume();
        else
            rb->audio_pause();
        break;
    case SKIP_TRACK:
        if (active >= 0)
        {
            if (position + 1 < queues[active].length)
                start_at(position + 1, 0);
            else
                advance_batch();
        }
        break;
    case RESTART_TRACK:
        if (active >= 0 && now_path[0])
            rb->audio_ff_rewind(0);
        break;
    case MANAGE_STATIONS: open_menu(MANAGE, ADD_STATION); break;
    case OPEN_SETTINGS: open_menu(SETTINGS, 0); break;
    case OPEN_TUNER: screen = TUNER; break;
    case EXIT_RADIO: return false;
    }
    return true;
}

static bool leave_menu(void)
{
    switch (screen)
    {
    case TUNER: open_menu(RADIO, CHOOSE_STATION); break;
    case SETTINGS:
        if (!save_settings())
            notice("Could not save radio settings");
        open_menu(RADIO, OPEN_SETTINGS);
        break;
    case STATIONS: open_menu(RADIO, CHOOSE_STATION); break;
    case ERAS: open_menu(STATIONS, ERA_GROUP); break;
    case MANAGE: open_menu(RADIO, MANAGE_STATIONS); break;
    case STATION_TYPE: open_menu(MANAGE, ADD_STATION); break;
    case NAME_OPTIONS: open_menu(EDIT, EDIT_NAME); break;
    case CONFIRM_DELETE: open_menu(EDIT, RESET_DELETE); break;
    case EDIT:
        if (station_type == EDIT_EXISTING)
            open_menu(MANAGE, edit_band);
        else
            open_menu(STATION_TYPE, station_type);
        break;
    case RADIO: return false;
    }
    return true;
}

static bool input(int action)
{
    if (pending >= 0)
    {
        if (back_action(action))
            pending = -1;
        return true;
    }

    if (screen == TUNER)
    {
        switch (action)
        {
        case ACTION_WPS_BROWSE:
        case ACTION_WPS_MENU:
        case ACTION_WPS_STOP:
        case ACTION_STD_CANCEL:
            return leave_menu();
        case ACTION_WPS_PLAY: return main_menu_action(PLAY_PAUSE);
        case ACTION_WPS_SKIPNEXT: return main_menu_action(SKIP_TRACK);
        case ACTION_WPS_SKIPPREV: return main_menu_action(RESTART_TRACK);
        }
        return true;
    }

    bool handled = rb->gui_synclist_do_button(&menu, &action);
    selected = MAX(0, rb->gui_synclist_get_sel_pos(&menu));
    if (handled)
        return true;
    if (back_action(action))
        return leave_menu();
    if (action != ACTION_STD_OK || !menu_count)
        return true;

    menu_dirty = true;
    int item = menu_items[selected];
    switch (screen)
    {
    case TUNER: break;
    case RADIO: return main_menu_action(item);
    case MANAGE: edit_station(item); break;
    case STATION_TYPE: choose_station_type(item); break;
    case EDIT: edit_action(item); break;
    case NAME_OPTIONS: choose_name(item); break;
    case SETTINGS: change_setting(item); break;
    case CONFIRM_DELETE:
        if (item == DELETE_STATION)
            finish_station_edit(true);
        else
            open_menu(EDIT, RESET_DELETE);
        break;
    case ERAS:
    case STATIONS:
        if (item == ERA_GROUP)
            open_menu(ERAS, settings[SAVED_ERA]);
        else
            begin_tune(item, false);
        break;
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
    FOR_NB_SCREENS(i)
        rb->viewportmanager_theme_enable(i, true, NULL);
    open_menu(RADIO, CHOOSE_STATION);

    int station = preferred_station();
    if (settings[SURPRISE] && station >= 0)
        begin_tune(station, true);

    while (!usb)
    {
        poll_audio();
        if (pending >= 0)
            tune();
        if (usb)
            break;
        if (pending < 0)
        {
            if (screen == TUNER)
                draw_tuner();
            else if (menu_dirty)
                draw_menu();
        }

        int context = screen == TUNER && pending < 0 ? CONTEXT_WPS : CONTEXT_LIST;
        int button = rb->get_action(context, HZ / 8);
        if (button == SYS_USB_CONNECTED)
            handle_usb(button);
        else if (button == SYS_POWEROFF || button == SYS_REBOOT)
        {
            save_settings();
            if (rb->default_event_handler(button) == button)
                break;
        }
        else if (IS_SYSEVENT(button))
            rb->default_event_handler(button);
        else if (!input(button))
            break;
    }

    restore_repeat();
    if (catalog >= 0)
        discard_catalog();
    if (!usb && !save_settings())
        rb->splash(HZ, "Could not save radio settings");
    FOR_NB_SCREENS(i)
        rb->viewportmanager_theme_undo(i, false);
    return usb ? PLUGIN_USB_CONNECTED : PLUGIN_OK;
}
