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

enum band {
    RANDOM_FM, ERA_70, ERA_80, ERA_90, ERA_00, ERA_10, NINETIES,
    FIRST_CUSTOM, BAND_COUNT = FIRST_CUSTOM + CUSTOM_STATIONS
};
enum radio_screen {
    RADIO, LIST_PLAYER, STATIONS, ERAS, SETTINGS, MANAGE, EDIT, NAME_OPTIONS,
    EDIT_YEAR, CONFIRM_DELETE
};
enum menu_item {
    ERA_GROUP = BAND_COUNT, OPEN_SETTINGS, MANAGE_STATIONS, EXIT_RADIO, ADD_STATION, SAVE_TO_STATION,
    CHOOSE_STATION, PLAY_PAUSE, NOW_PLAYING, SKIP_TRACK, RESTART_TRACK
};
enum edit_item { EDIT_NAME, FROM_YEAR, TO_YEAR, GENRE, COMPOSER, VISIBLE, PREVIEW_STATION, SAVE_STATION, RESET_DELETE, STATION_SOURCE, EDIT_JINGLE };
enum name_option { USE_SUGGESTION, OWN_NAME };
enum setting {
    SURPRISE, DELAY_MIN, DELAY_MAX, RANDOM_POSITION, REMEMBER, FULL_CYCLE,
    DIFFERENT_ARTIST, SAVED_BAND, SAVED_ERA, LIVE_DIAL, STANDARD_UI, STATION_IDS, SETTING_COUNT, TUNER_THEME, PACKS
};

static const char *const era_label[] = {"1970s", "1980s", "1990s", "2000s", "2010s"};
static const char *const edit_label[] = {
    "Name", "From year", "To year", "Genre", "Composer", "Show in list"
};
static const char *const setting_label[] = {
    "Surprise Start", "Minimum delay", "Maximum delay", "Random position",
    "Remember last station", "Repeat after full cycle", "Separate same artist",
    [LIVE_DIAL] = "Live Dial",
    [STATION_IDS] = "Station IDs"
};
static const char *const queue_files[] = {"queue-a.m3u8", "queue-b.m3u8"};
static const uint8_t defaults[] = {1, 0, 8, 0, 1, 1, 1, RANDOM_FM, ERA_90, 0, 0, 1};
static uint8_t settings[SETTING_COUNT];

struct station {
    uint16_t from, to;
    bool visible;
    char name[STATION_NAME_SIZE];
    char genre[TAGCACHE_BUFSZ];
    char composer[TAGCACHE_BUFSZ];
    char playlist[MAX_PATH];
    char jingle[MAX_PATH];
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
    bool off_air;
    uint32_t live_tick;
    unsigned long live_elapsed, live_duration;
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
static int jingle_index = -1;
static bool station_id_playing;
static unsigned long after_jingle_ms;
static bool batch_has_played;
static int position;
static enum radio_screen screen;
static struct gui_synclist standard_menu;
static bool standard_menu_dirty;
static bool settings_start_standard;
static bool standard_view;
static fb_data *system_backdrop;
static long shown_message_until;
static int selected;
static int menu_items[BAND_COUNT + 4], menu_count;
static int edit_band, year_value, year_place;
static const char *message;
static long message_until;
static uint32_t random_state;
static char path[MAX_PATH];
static char title[MAX_PATH], artist[MAX_PATH], album[MAX_PATH], now_path[MAX_PATH];
static unsigned long elapsed, duration;
static int year;
static long track_since;
static void open_player(void);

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
           !rb->strcasecmp(a->genre, b->genre) && !rb->strcasecmp(a->composer, b->composer) &&
           !rb->strcmp(a->playlist, b->playlist);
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

/* Shared station_settings: begin */
static bool linked_playlist(const char *source)
{
    return source[0] == '/' || !rb->strcmp(source, "@") || !rb->strcmp(source, "?");
}

static void load_stations(void)
{
    char magic[4];
    int fd = rb->open(STATIONS_PATH, O_RDONLY);
    int version = 0;
    if (fd >= 0 && rb->read(fd, magic, sizeof(magic)) == sizeof(magic) &&
        !rb->memcmp(magic, "RBS", 3) && magic[3] >= '1' && magic[3] <= '3')
        version = magic[3] - '0';

    for (int band = 0; band < BAND_COUNT; ++band)
    {
        struct station *station = &stations[band];
        default_station(band, station);
        if (!version)
            continue;
        uint8_t data[5];
        rb->memset(&draft, 0, sizeof(draft));
        if (rb->read(fd, data, sizeof(data)) != sizeof(data) ||
            rb->read(fd, draft.name, sizeof(draft.name)) != sizeof(draft.name) ||
            rb->read(fd, draft.genre, sizeof(draft.genre)) != sizeof(draft.genre) ||
            rb->read(fd, draft.composer, sizeof(draft.composer)) != sizeof(draft.composer) ||
            (version >= 2 && rb->read(fd, draft.playlist, sizeof(draft.playlist)) != sizeof(draft.playlist)) ||
            (version >= 3 && rb->read(fd, draft.jingle, sizeof(draft.jingle)) != sizeof(draft.jingle)))
        {
            version = 0;
            continue;
        }
        draft.from = data[0] | (data[1] << 8);
        draft.to = data[2] | (data[3] << 8);
        draft.visible = data[4] != 0;
        if (!rb->memchr(draft.name, '\0', sizeof(draft.name)) ||
            !rb->memchr(draft.genre, '\0', sizeof(draft.genre)) ||
            !rb->memchr(draft.composer, '\0', sizeof(draft.composer)) ||
            !rb->memchr(draft.playlist, '\0', sizeof(draft.playlist)) ||
            !rb->memchr(draft.jingle, '\0', sizeof(draft.jingle)) ||
            (draft.playlist[0] && (band < FIRST_CUSTOM || !draft.name[0] ||
                                  !linked_playlist(draft.playlist))) ||
            (draft.jingle[0] && (draft.jingle[0] != '/' || !draft.name[0])) ||
            !valid_years(&draft) || (!draft.name[0] && band < FIRST_CUSTOM))
            continue;
        if (draft.name[0] && (band >= FIRST_CUSTOM || !same_filters(station, &draft)))
            stale_bands |= 1u << band;
        *station = draft;
    }
    if (fd >= 0)
        rb->close(fd);
}

static const struct station *replacement_at(int band, uint16_t mask,
                                            const struct station **replacements)
{
    if (mask & (1u << band))
        return (*replacements)++;
    return &stations[band];
}

/* A set of replacements is written in band order, in one atomic save. */
static bool save_station_set(uint16_t mask, const struct station *replacements)
{
    int fd = rb->open(STATIONS_PATH ".tmp", O_CREAT | O_TRUNC | O_WRONLY, 0666);
    if (fd < 0)
        return false;
    unsigned int version = 1;
    const struct station *next = replacements;
    for (int band = 0; band < BAND_COUNT; ++band)
    {
        const struct station *entry = replacement_at(band, mask, &next);
        if (entry->jingle[0])
            version = 3;
        else if (entry->playlist[0] && version == 1)
            version = 2;
    }
    char magic[] = {'R', 'B', 'S', '0' + version};
    bool ok = rb->write(fd, magic, sizeof(magic)) == sizeof(magic);
    next = replacements;
    for (int band = 0; ok && band < BAND_COUNT; ++band)
    {
        const struct station *entry = replacement_at(band, mask, &next);
        uint8_t data[] = {entry->from, entry->from >> 8, entry->to, entry->to >> 8, entry->visible};
        ok = rb->write(fd, data, sizeof(data)) == sizeof(data) &&
             rb->write(fd, entry->name, sizeof(entry->name)) == sizeof(entry->name) &&
             rb->write(fd, entry->genre, sizeof(entry->genre)) == sizeof(entry->genre) &&
             rb->write(fd, entry->composer, sizeof(entry->composer)) == sizeof(entry->composer) &&
             (version < 2 || rb->write(fd, entry->playlist, sizeof(entry->playlist)) == sizeof(entry->playlist)) &&
             (version < 3 || rb->write(fd, entry->jingle, sizeof(entry->jingle)) == sizeof(entry->jingle));
    }
    if (rb->close(fd) < 0)
        ok = false;
    if (ok && rb->rename(STATIONS_PATH ".tmp", STATIONS_PATH) == 0)
        return true;
    rb->remove(STATIONS_PATH ".tmp");
    return false;
}

static bool save_stations(int changed, const struct station *replacement)
{
    return save_station_set(1u << changed, replacement);
}
/* Shared station_settings: end */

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
    if (size < (ssize_t)sizeof(data) - 3 || rb->memcmp(data, "RBR1", 4))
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
        else if ((i < SAVED_BAND || i == LIVE_DIAL || i == STANDARD_UI || i == STATION_IDS) && value <= 1)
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
    size_t size = sizeof(data);
    if (settings[STATION_IDS])
    {
        --size;
        if (!settings[STANDARD_UI])
            size -= settings[LIVE_DIAL] ? 1 : 2;
    }
    bool ok = rb->write(fd, data, size) == (ssize_t)size;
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
    standard_menu_dirty = true;
}

static void restore_repeat(void)
{
    if (repeat_overridden)
    {
        rb->global_settings->repeat_mode = saved_repeat;
        repeat_overridden = false;
    }
}

/* Shared playlist_storage: begin */
#define PLAYLIST_TEMP RADIO_DIR "/playlist-index.tmp"
#define ARTIST_UNREAD TRACK_AVAILABLE

static unsigned int playlist_floor;
static uint16_t playlist_bands;
static int playlist_reader = -1;
static int playlist_reader_band = -1;

static void playlist_filename(char *buffer, size_t size, int band, bool index)
{
    rb->snprintf(buffer, size, index ? RADIO_DIR "/index-%d.tmp" :
                 RADIO_DIR "/station-%d.m3u8", band - FIRST_CUSTOM + 1);
}

static const char *playlist_source(const struct station *station, int band,
                                   char *buffer, size_t size)
{
    if (station->playlist[0] != '@')
        return station->playlist;
    playlist_filename(buffer, size, band, false);
    return buffer;
}

static void close_playlist_reader(void)
{
    if (playlist_reader >= 0)
        rb->close(playlist_reader);
    playlist_reader = playlist_reader_band = -1;
}

static void discard_playlist_indexes(void)
{
    close_playlist_reader();
    rb->remove(PLAYLIST_TEMP);
    for (int band = FIRST_CUSTOM; band < BAND_COUNT; ++band)
    {
        char filename[sizeof(RADIO_DIR) + 32];
        playlist_filename(filename, sizeof(filename), band, true);
        rb->remove(filename);
    }
}
/* Shared playlist_storage: end */

static void flush_radio(void *unused)
{
    (void)unused;
    save_settings();
    restore_repeat();
    discard_playlist_indexes();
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

/* Shared theme_palette: begin */
enum theme_role {
    THEME_BACKGROUND, THEME_PANEL, THEME_ACCENT, THEME_HIGHLIGHT,
    THEME_TEXT, THEME_MUTED, THEME_RULE, THEME_ROLE_COUNT
};

#ifdef HAVE_LCD_COLOR
enum theme_id { THEME_CLASSIC, THEME_AMBER, THEME_ICE, THEME_PLUM,
                THEME_CONTRAST, THEME_CUSTOM, THEME_COUNT };

struct theme_config {
    uint8_t id;
    uint8_t accent[3];
    uint8_t tint[3];
};

static const struct theme_config classic_theme = {THEME_CLASSIC, {130, 239, 164}, {5, 12, 11}};
static const char *const theme_names[] = {
    "Classic Green", "Amber Dash", "Ice Blue", "Neon Plum", "High Contrast", "Custom"
};
static const unsigned int theme_palettes[THEME_CUSTOM][THEME_ROLE_COUNT] = {
    [THEME_CLASSIC] = {
        LCD_RGBPACK(5, 12, 11), LCD_RGBPACK(12, 21, 20), LCD_RGBPACK(130, 239, 164),
        LCD_RGBPACK(255, 184, 86), LCD_RGBPACK(223, 240, 217),
        LCD_RGBPACK(121, 159, 145), LCD_RGBPACK(39, 76, 61),
    },
    [THEME_AMBER] = {
        LCD_RGBPACK(18, 9, 3), LCD_RGBPACK(36, 20, 7), LCD_RGBPACK(255, 188, 80),
        LCD_RGBPACK(255, 235, 159), LCD_RGBPACK(255, 242, 216),
        LCD_RGBPACK(199, 157, 107), LCD_RGBPACK(109, 65, 27),
    },
    [THEME_ICE] = {
        LCD_RGBPACK(4, 13, 27), LCD_RGBPACK(12, 28, 47), LCD_RGBPACK(123, 218, 253),
        LCD_RGBPACK(232, 224, 142), LCD_RGBPACK(229, 244, 255),
        LCD_RGBPACK(150, 178, 209), LCD_RGBPACK(48, 86, 128),
    },
    [THEME_PLUM] = {
        LCD_RGBPACK(19, 7, 29), LCD_RGBPACK(37, 17, 53), LCD_RGBPACK(241, 150, 229),
        LCD_RGBPACK(128, 237, 218), LCD_RGBPACK(253, 232, 250),
        LCD_RGBPACK(191, 157, 207), LCD_RGBPACK(111, 63, 135),
    },
    [THEME_CONTRAST] = {
        LCD_RGBPACK(0, 0, 0), LCD_RGBPACK(24, 24, 24), LCD_RGBPACK(255, 255, 255),
        LCD_RGBPACK(255, 222, 42), LCD_RGBPACK(255, 255, 255),
        LCD_RGBPACK(200, 200, 200), LCD_RGBPACK(103, 103, 103),
    },
};

static void build_custom_palette(const struct theme_config *config, unsigned int *palette)
{
    unsigned int high = MAX(36u, MAX((unsigned int)config->tint[0],
                                   MAX((unsigned int)config->tint[1], (unsigned int)config->tint[2])));
    unsigned int r = config->tint[0] * 36u / high;
    unsigned int g = config->tint[1] * 36u / high;
    unsigned int b = config->tint[2] * 36u / high;
    palette[THEME_BACKGROUND] = LCD_RGBPACK(r, g, b);
    palette[THEME_PANEL] = LCD_RGBPACK(r + 13, g + 13, b + 13);
    palette[THEME_RULE] = LCD_RGBPACK(r + 52, g + 52, b + 52);
    palette[THEME_MUTED] = LCD_RGBPACK(158 + r, 158 + g, 158 + b);
    palette[THEME_TEXT] = LCD_RGBPACK(244, 244, 244);
    palette[THEME_HIGHLIGHT] = LCD_RGBPACK(255, 217, 134);

    r = config->accent[0];
    g = config->accent[1];
    b = config->accent[2];
    unsigned int lightness = (54 * r + 183 * g + 19 * b) / 256;
    if (lightness < 190)
    {
        /* Blend dark accents toward white so text remains readable. */
        unsigned int blend = (190 - lightness) * 255 / (255 - lightness);
        r += (255 - r) * blend / 255;
        g += (255 - g) * blend / 255;
        b += (255 - b) * blend / 255;
    }
    palette[THEME_ACCENT] = LCD_RGBPACK(r, g, b);
}
#endif
/* Shared theme_palette: end */

/* Shared theme_settings: begin */
static int modal_list_event(int action, struct gui_synclist *list);

static const char *text_list_row(int row, void *data, char *buffer, size_t size)
{
    (void)buffer;
    (void)size;
    return ((const char *const *)data)[row];
}

static int show_text_list(char *title, const char *const *items, int count, int selection)
{
    struct simplelist_info info;
    rb->simplelist_info_init(&info, title, count, (void *)items);
    info.selection = selection;
    info.get_name = text_list_row;
    info.action_callback = modal_list_event;
    info.hide_theme = true;
    if (rb->simplelist_show_list(&info))
    {
        usb = true;
        flush_radio(NULL);
    }
    return usb ? -1 : info.selection;
}

#ifdef HAVE_LCD_COLOR
#define THEME_PATH RADIO_DIR "/theme"

static struct theme_config tuner_theme;
static unsigned int custom_palette[THEME_ROLE_COUNT];
static const unsigned int *palette = theme_palettes[THEME_CLASSIC];

static unsigned int theme_color(enum theme_role role)
{
    return palette[role];
}

static void apply_theme(const struct theme_config *config)
{
    tuner_theme = *config;
    if (config->id == THEME_CUSTOM)
    {
        build_custom_palette(config, custom_palette);
        palette = custom_palette;
    }
    else
        palette = theme_palettes[config->id];
}

static void load_theme(void)
{
    struct theme_config config = classic_theme;
    uint8_t record[11];
    int fd = rb->open(THEME_PATH, O_RDONLY);
    if (fd >= 0)
    {
        ssize_t size = rb->read(fd, record, sizeof(record));
        rb->close(fd);
        if (size == sizeof(record) && !rb->memcmp(record, "RBT1", 4) &&
            record[4] < THEME_COUNT)
        {
            config.id = record[4];
            rb->memcpy(config.accent, record + 5, sizeof(config.accent));
            rb->memcpy(config.tint, record + 8, sizeof(config.tint));
        }
    }
    apply_theme(&config);
}

static bool save_theme(const struct theme_config *config)
{
    uint8_t record[] = {'R', 'B', 'T', '1', config->id,
                        config->accent[0], config->accent[1], config->accent[2],
                        config->tint[0], config->tint[1], config->tint[2]};
    int fd = rb->open(THEME_PATH ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    bool ok = false;
    if (fd >= 0)
    {
        ok = rb->write(fd, record, sizeof(record)) == sizeof(record);
        if (rb->close(fd) < 0)
            ok = false;
    }
    if (ok && rb->rename(THEME_PATH ".tmp", THEME_PATH) == 0)
    {
        apply_theme(config);
        return true;
    }
    rb->remove(THEME_PATH ".tmp");
    notice("Could not save tuner theme");
    return false;
}

static void pick_theme_color(char *title, uint8_t *rgb)
{
    unsigned int before = LCD_RGBPACK(rgb[0], rgb[1], rgb[2]);
    unsigned int color = before;
    if (rb->set_color(rb->screens[SCREEN_MAIN], title, &color, (unsigned int)-1))
    {
        usb = true;
        flush_radio(NULL);
    }
    else if (color != before)
    {
        rgb[0] = RGB_UNPACK_RED(color);
        rgb[1] = RGB_UNPACK_GREEN(color);
        rgb[2] = RGB_UNPACK_BLUE(color);
    }
}

static void edit_custom_theme(struct theme_config *config)
{
    enum { PICK_ACCENT, PICK_TINT, APPLY_CUSTOM, RESET_CUSTOM };
    static const char *const choices[] = {
        "Accent color", "Background tint", "Apply custom colors", "Reset custom colors"
    };
    int row = PICK_ACCENT;
    while (!usb)
    {
        row = show_text_list("Custom colors", choices, ARRAYLEN(choices), row);
        switch (row)
        {
        case PICK_ACCENT: pick_theme_color("Accent color", config->accent); break;
        case PICK_TINT: pick_theme_color("Background tint", config->tint); break;
        case APPLY_CUSTOM: config->id = THEME_CUSTOM; save_theme(config); return;
        case RESET_CUSTOM: *config = classic_theme; break;
        default: return;
        }
    }
}

static void choose_theme(void)
{
    const char *items[THEME_COUNT];
    for (int i = 0; i < THEME_CUSTOM; ++i)
        items[i] = theme_names[i];
    items[THEME_CUSTOM] = "Custom colors…";
    int row = show_text_list("Tuner theme", items, ARRAYLEN(items), tuner_theme.id);
    if (row < 0)
        return;
    struct theme_config config = tuner_theme;
    if (row == THEME_CUSTOM)
        edit_custom_theme(&config);
    else if (row != tuner_theme.id)
    {
        config.id = row;
        save_theme(&config);
    }
}
#endif
/* Shared theme_settings: end */

static void label(int x, int y, unsigned color, const char *str)
{
    rb->lcd_set_foreground(color);
    rb->lcd_putsxy(x, y, str);
}

static void rule(int y)
{
    rb->lcd_set_foreground(theme_color(THEME_RULE));
    rb->lcd_hline(16, 303, y);
}

static void frame(const char *heading)
{
    rb->lcd_set_viewport(NULL);
    rb->lcd_set_drawmode(DRMODE_SOLID);
    rb->lcd_setfont(FONT_SYSFIXED);
    rb->lcd_set_background(theme_color(THEME_BACKGROUND));
    rb->lcd_clear_display();
    rb->lcd_set_foreground(theme_color(THEME_PANEL));
    rb->lcd_fillrect(0, 0, LCD_WIDTH, 31);
    label(16, 11, theme_color(THEME_ACCENT), "ROCKBOX RADIO");
    label(208, 11, theme_color(THEME_MUTED), heading);
    rule(31);
    rule(216);
}

static void draw_tuning(const char *status, unsigned int indexed)
{
    if (settings[STANDARD_UI])
    {
        if (indexed)
            rb->splashf(0, "%s  %u tracks", status, indexed);
        else
            rb->splash(0, status);
        return;
    }

    unsigned int phase = (unsigned long)*rb->current_tick / (HZ / 12);
    char count[40];
    frame("TUNER");
    label(24, 63, theme_color(THEME_ACCENT), stations[pending].name);
    label(24, 110, theme_color(THEME_HIGHLIGHT), status);
    if (indexed)
    {
        rb->snprintf(count, sizeof(count), "%u tracks read", indexed);
        label(24, 126, theme_color(THEME_TEXT), count);
    }
    int marker = phase % 38;
    for (int i = 0; i < 38; ++i)
    {
        rb->lcd_set_foreground(i == marker ? theme_color(THEME_HIGHLIGHT) : i % 5 == 0 ? theme_color(THEME_ACCENT) : theme_color(THEME_RULE));
        rb->lcd_fillrect(24 + 7 * i, 151, 2, i % 5 == 0 ? 18 : 11);
    }
    label(16, 224, theme_color(THEME_MUTED), "MENU  Cancel");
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

/* Shared matching: begin */
struct label_span {
    const unsigned char *text;
    size_t size;
};

struct fold_range {
    uint32_t first, last;
    int32_t delta;
    uint8_t step;
};

struct fold_expansion {
    uint32_t code, folded[3];
};

/* Fold tables: begin */
/* Unicode 15.1.0 default case folding. */
static const struct fold_range fold_ranges[] = {
    {0xb5, 0xb5, 775, 1},
    {0xc0, 0xd6, 32, 1},
    {0xd8, 0xde, 32, 1},
    {0x100, 0x12e, 1, 2},
    {0x132, 0x136, 1, 2},
    {0x139, 0x147, 1, 2},
    {0x14a, 0x176, 1, 2},
    {0x178, 0x178, -121, 1},
    {0x179, 0x17d, 1, 2},
    {0x17f, 0x17f, -268, 1},
    {0x181, 0x181, 210, 1},
    {0x182, 0x184, 1, 2},
    {0x186, 0x186, 206, 1},
    {0x187, 0x187, 1, 1},
    {0x189, 0x18a, 205, 1},
    {0x18b, 0x18b, 1, 1},
    {0x18e, 0x18e, 79, 1},
    {0x18f, 0x18f, 202, 1},
    {0x190, 0x190, 203, 1},
    {0x191, 0x191, 1, 1},
    {0x193, 0x193, 205, 1},
    {0x194, 0x194, 207, 1},
    {0x196, 0x196, 211, 1},
    {0x197, 0x197, 209, 1},
    {0x198, 0x198, 1, 1},
    {0x19c, 0x19c, 211, 1},
    {0x19d, 0x19d, 213, 1},
    {0x19f, 0x19f, 214, 1},
    {0x1a0, 0x1a4, 1, 2},
    {0x1a6, 0x1a6, 218, 1},
    {0x1a7, 0x1a7, 1, 1},
    {0x1a9, 0x1a9, 218, 1},
    {0x1ac, 0x1ac, 1, 1},
    {0x1ae, 0x1ae, 218, 1},
    {0x1af, 0x1af, 1, 1},
    {0x1b1, 0x1b2, 217, 1},
    {0x1b3, 0x1b5, 1, 2},
    {0x1b7, 0x1b7, 219, 1},
    {0x1b8, 0x1b8, 1, 1},
    {0x1bc, 0x1bc, 1, 1},
    {0x1c4, 0x1c4, 2, 1},
    {0x1c5, 0x1c5, 1, 1},
    {0x1c7, 0x1c7, 2, 1},
    {0x1c8, 0x1c8, 1, 1},
    {0x1ca, 0x1ca, 2, 1},
    {0x1cb, 0x1db, 1, 2},
    {0x1de, 0x1ee, 1, 2},
    {0x1f1, 0x1f1, 2, 1},
    {0x1f2, 0x1f4, 1, 2},
    {0x1f6, 0x1f6, -97, 1},
    {0x1f7, 0x1f7, -56, 1},
    {0x1f8, 0x21e, 1, 2},
    {0x220, 0x220, -130, 1},
    {0x222, 0x232, 1, 2},
    {0x23a, 0x23a, 10795, 1},
    {0x23b, 0x23b, 1, 1},
    {0x23d, 0x23d, -163, 1},
    {0x23e, 0x23e, 10792, 1},
    {0x241, 0x241, 1, 1},
    {0x243, 0x243, -195, 1},
    {0x244, 0x244, 69, 1},
    {0x245, 0x245, 71, 1},
    {0x246, 0x24e, 1, 2},
    {0x345, 0x345, 116, 1},
    {0x370, 0x372, 1, 2},
    {0x376, 0x376, 1, 1},
    {0x37f, 0x37f, 116, 1},
    {0x386, 0x386, 38, 1},
    {0x388, 0x38a, 37, 1},
    {0x38c, 0x38c, 64, 1},
    {0x38e, 0x38f, 63, 1},
    {0x391, 0x3a1, 32, 1},
    {0x3a3, 0x3ab, 32, 1},
    {0x3c2, 0x3c2, 1, 1},
    {0x3cf, 0x3cf, 8, 1},
    {0x3d0, 0x3d0, -30, 1},
    {0x3d1, 0x3d1, -25, 1},
    {0x3d5, 0x3d5, -15, 1},
    {0x3d6, 0x3d6, -22, 1},
    {0x3d8, 0x3ee, 1, 2},
    {0x3f0, 0x3f0, -54, 1},
    {0x3f1, 0x3f1, -48, 1},
    {0x3f4, 0x3f4, -60, 1},
    {0x3f5, 0x3f5, -64, 1},
    {0x3f7, 0x3f7, 1, 1},
    {0x3f9, 0x3f9, -7, 1},
    {0x3fa, 0x3fa, 1, 1},
    {0x3fd, 0x3ff, -130, 1},
    {0x400, 0x40f, 80, 1},
    {0x410, 0x42f, 32, 1},
    {0x460, 0x480, 1, 2},
    {0x48a, 0x4be, 1, 2},
    {0x4c0, 0x4c0, 15, 1},
    {0x4c1, 0x4cd, 1, 2},
    {0x4d0, 0x52e, 1, 2},
    {0x531, 0x556, 48, 1},
    {0x10a0, 0x10c5, 7264, 1},
    {0x10c7, 0x10c7, 7264, 1},
    {0x10cd, 0x10cd, 7264, 1},
    {0x13f8, 0x13fd, -8, 1},
    {0x1c80, 0x1c80, -6222, 1},
    {0x1c81, 0x1c81, -6221, 1},
    {0x1c82, 0x1c82, -6212, 1},
    {0x1c83, 0x1c84, -6210, 1},
    {0x1c85, 0x1c85, -6211, 1},
    {0x1c86, 0x1c86, -6204, 1},
    {0x1c87, 0x1c87, -6180, 1},
    {0x1c88, 0x1c88, 35267, 1},
    {0x1c90, 0x1cba, -3008, 1},
    {0x1cbd, 0x1cbf, -3008, 1},
    {0x1e00, 0x1e94, 1, 2},
    {0x1e9b, 0x1e9b, -58, 1},
    {0x1ea0, 0x1efe, 1, 2},
    {0x1f08, 0x1f0f, -8, 1},
    {0x1f18, 0x1f1d, -8, 1},
    {0x1f28, 0x1f2f, -8, 1},
    {0x1f38, 0x1f3f, -8, 1},
    {0x1f48, 0x1f4d, -8, 1},
    {0x1f59, 0x1f5f, -8, 2},
    {0x1f68, 0x1f6f, -8, 1},
    {0x1fb8, 0x1fb9, -8, 1},
    {0x1fba, 0x1fbb, -74, 1},
    {0x1fbe, 0x1fbe, -7173, 1},
    {0x1fc8, 0x1fcb, -86, 1},
    {0x1fd8, 0x1fd9, -8, 1},
    {0x1fda, 0x1fdb, -100, 1},
    {0x1fe8, 0x1fe9, -8, 1},
    {0x1fea, 0x1feb, -112, 1},
    {0x1fec, 0x1fec, -7, 1},
    {0x1ff8, 0x1ff9, -128, 1},
    {0x1ffa, 0x1ffb, -126, 1},
    {0x2126, 0x2126, -7517, 1},
    {0x212a, 0x212a, -8383, 1},
    {0x212b, 0x212b, -8262, 1},
    {0x2132, 0x2132, 28, 1},
    {0x2160, 0x216f, 16, 1},
    {0x2183, 0x2183, 1, 1},
    {0x24b6, 0x24cf, 26, 1},
    {0x2c00, 0x2c2f, 48, 1},
    {0x2c60, 0x2c60, 1, 1},
    {0x2c62, 0x2c62, -10743, 1},
    {0x2c63, 0x2c63, -3814, 1},
    {0x2c64, 0x2c64, -10727, 1},
    {0x2c67, 0x2c6b, 1, 2},
    {0x2c6d, 0x2c6d, -10780, 1},
    {0x2c6e, 0x2c6e, -10749, 1},
    {0x2c6f, 0x2c6f, -10783, 1},
    {0x2c70, 0x2c70, -10782, 1},
    {0x2c72, 0x2c72, 1, 1},
    {0x2c75, 0x2c75, 1, 1},
    {0x2c7e, 0x2c7f, -10815, 1},
    {0x2c80, 0x2ce2, 1, 2},
    {0x2ceb, 0x2ced, 1, 2},
    {0x2cf2, 0x2cf2, 1, 1},
    {0xa640, 0xa66c, 1, 2},
    {0xa680, 0xa69a, 1, 2},
    {0xa722, 0xa72e, 1, 2},
    {0xa732, 0xa76e, 1, 2},
    {0xa779, 0xa77b, 1, 2},
    {0xa77d, 0xa77d, -35332, 1},
    {0xa77e, 0xa786, 1, 2},
    {0xa78b, 0xa78b, 1, 1},
    {0xa78d, 0xa78d, -42280, 1},
    {0xa790, 0xa792, 1, 2},
    {0xa796, 0xa7a8, 1, 2},
    {0xa7aa, 0xa7aa, -42308, 1},
    {0xa7ab, 0xa7ab, -42319, 1},
    {0xa7ac, 0xa7ac, -42315, 1},
    {0xa7ad, 0xa7ad, -42305, 1},
    {0xa7ae, 0xa7ae, -42308, 1},
    {0xa7b0, 0xa7b0, -42258, 1},
    {0xa7b1, 0xa7b1, -42282, 1},
    {0xa7b2, 0xa7b2, -42261, 1},
    {0xa7b3, 0xa7b3, 928, 1},
    {0xa7b4, 0xa7c2, 1, 2},
    {0xa7c4, 0xa7c4, -48, 1},
    {0xa7c5, 0xa7c5, -42307, 1},
    {0xa7c6, 0xa7c6, -35384, 1},
    {0xa7c7, 0xa7c9, 1, 2},
    {0xa7d0, 0xa7d0, 1, 1},
    {0xa7d6, 0xa7d8, 1, 2},
    {0xa7f5, 0xa7f5, 1, 1},
    {0xab70, 0xabbf, -38864, 1},
    {0xff21, 0xff3a, 32, 1},
    {0x10400, 0x10427, 40, 1},
    {0x104b0, 0x104d3, 40, 1},
    {0x10570, 0x1057a, 39, 1},
    {0x1057c, 0x1058a, 39, 1},
    {0x1058c, 0x10592, 39, 1},
    {0x10594, 0x10595, 39, 1},
    {0x10c80, 0x10cb2, 64, 1},
    {0x118a0, 0x118bf, 32, 1},
    {0x16e40, 0x16e5f, 32, 1},
    {0x1e900, 0x1e921, 34, 1},
};

static const struct fold_expansion fold_expansions[] = {
    {0xdf, {0x73, 0x73, 0x0}},
    {0x130, {0x69, 0x307, 0x0}},
    {0x149, {0x2bc, 0x6e, 0x0}},
    {0x1f0, {0x6a, 0x30c, 0x0}},
    {0x390, {0x3b9, 0x308, 0x301}},
    {0x3b0, {0x3c5, 0x308, 0x301}},
    {0x587, {0x565, 0x582, 0x0}},
    {0x1e96, {0x68, 0x331, 0x0}},
    {0x1e97, {0x74, 0x308, 0x0}},
    {0x1e98, {0x77, 0x30a, 0x0}},
    {0x1e99, {0x79, 0x30a, 0x0}},
    {0x1e9a, {0x61, 0x2be, 0x0}},
    {0x1e9e, {0x73, 0x73, 0x0}},
    {0x1f50, {0x3c5, 0x313, 0x0}},
    {0x1f52, {0x3c5, 0x313, 0x300}},
    {0x1f54, {0x3c5, 0x313, 0x301}},
    {0x1f56, {0x3c5, 0x313, 0x342}},
    {0x1f80, {0x1f00, 0x3b9, 0x0}},
    {0x1f81, {0x1f01, 0x3b9, 0x0}},
    {0x1f82, {0x1f02, 0x3b9, 0x0}},
    {0x1f83, {0x1f03, 0x3b9, 0x0}},
    {0x1f84, {0x1f04, 0x3b9, 0x0}},
    {0x1f85, {0x1f05, 0x3b9, 0x0}},
    {0x1f86, {0x1f06, 0x3b9, 0x0}},
    {0x1f87, {0x1f07, 0x3b9, 0x0}},
    {0x1f88, {0x1f00, 0x3b9, 0x0}},
    {0x1f89, {0x1f01, 0x3b9, 0x0}},
    {0x1f8a, {0x1f02, 0x3b9, 0x0}},
    {0x1f8b, {0x1f03, 0x3b9, 0x0}},
    {0x1f8c, {0x1f04, 0x3b9, 0x0}},
    {0x1f8d, {0x1f05, 0x3b9, 0x0}},
    {0x1f8e, {0x1f06, 0x3b9, 0x0}},
    {0x1f8f, {0x1f07, 0x3b9, 0x0}},
    {0x1f90, {0x1f20, 0x3b9, 0x0}},
    {0x1f91, {0x1f21, 0x3b9, 0x0}},
    {0x1f92, {0x1f22, 0x3b9, 0x0}},
    {0x1f93, {0x1f23, 0x3b9, 0x0}},
    {0x1f94, {0x1f24, 0x3b9, 0x0}},
    {0x1f95, {0x1f25, 0x3b9, 0x0}},
    {0x1f96, {0x1f26, 0x3b9, 0x0}},
    {0x1f97, {0x1f27, 0x3b9, 0x0}},
    {0x1f98, {0x1f20, 0x3b9, 0x0}},
    {0x1f99, {0x1f21, 0x3b9, 0x0}},
    {0x1f9a, {0x1f22, 0x3b9, 0x0}},
    {0x1f9b, {0x1f23, 0x3b9, 0x0}},
    {0x1f9c, {0x1f24, 0x3b9, 0x0}},
    {0x1f9d, {0x1f25, 0x3b9, 0x0}},
    {0x1f9e, {0x1f26, 0x3b9, 0x0}},
    {0x1f9f, {0x1f27, 0x3b9, 0x0}},
    {0x1fa0, {0x1f60, 0x3b9, 0x0}},
    {0x1fa1, {0x1f61, 0x3b9, 0x0}},
    {0x1fa2, {0x1f62, 0x3b9, 0x0}},
    {0x1fa3, {0x1f63, 0x3b9, 0x0}},
    {0x1fa4, {0x1f64, 0x3b9, 0x0}},
    {0x1fa5, {0x1f65, 0x3b9, 0x0}},
    {0x1fa6, {0x1f66, 0x3b9, 0x0}},
    {0x1fa7, {0x1f67, 0x3b9, 0x0}},
    {0x1fa8, {0x1f60, 0x3b9, 0x0}},
    {0x1fa9, {0x1f61, 0x3b9, 0x0}},
    {0x1faa, {0x1f62, 0x3b9, 0x0}},
    {0x1fab, {0x1f63, 0x3b9, 0x0}},
    {0x1fac, {0x1f64, 0x3b9, 0x0}},
    {0x1fad, {0x1f65, 0x3b9, 0x0}},
    {0x1fae, {0x1f66, 0x3b9, 0x0}},
    {0x1faf, {0x1f67, 0x3b9, 0x0}},
    {0x1fb2, {0x1f70, 0x3b9, 0x0}},
    {0x1fb3, {0x3b1, 0x3b9, 0x0}},
    {0x1fb4, {0x3ac, 0x3b9, 0x0}},
    {0x1fb6, {0x3b1, 0x342, 0x0}},
    {0x1fb7, {0x3b1, 0x342, 0x3b9}},
    {0x1fbc, {0x3b1, 0x3b9, 0x0}},
    {0x1fc2, {0x1f74, 0x3b9, 0x0}},
    {0x1fc3, {0x3b7, 0x3b9, 0x0}},
    {0x1fc4, {0x3ae, 0x3b9, 0x0}},
    {0x1fc6, {0x3b7, 0x342, 0x0}},
    {0x1fc7, {0x3b7, 0x342, 0x3b9}},
    {0x1fcc, {0x3b7, 0x3b9, 0x0}},
    {0x1fd2, {0x3b9, 0x308, 0x300}},
    {0x1fd3, {0x3b9, 0x308, 0x301}},
    {0x1fd6, {0x3b9, 0x342, 0x0}},
    {0x1fd7, {0x3b9, 0x308, 0x342}},
    {0x1fe2, {0x3c5, 0x308, 0x300}},
    {0x1fe3, {0x3c5, 0x308, 0x301}},
    {0x1fe4, {0x3c1, 0x313, 0x0}},
    {0x1fe6, {0x3c5, 0x342, 0x0}},
    {0x1fe7, {0x3c5, 0x308, 0x342}},
    {0x1ff2, {0x1f7c, 0x3b9, 0x0}},
    {0x1ff3, {0x3c9, 0x3b9, 0x0}},
    {0x1ff4, {0x3ce, 0x3b9, 0x0}},
    {0x1ff6, {0x3c9, 0x342, 0x0}},
    {0x1ff7, {0x3c9, 0x342, 0x3b9}},
    {0x1ffc, {0x3c9, 0x3b9, 0x0}},
    {0xfb00, {0x66, 0x66, 0x0}},
    {0xfb01, {0x66, 0x69, 0x0}},
    {0xfb02, {0x66, 0x6c, 0x0}},
    {0xfb03, {0x66, 0x66, 0x69}},
    {0xfb04, {0x66, 0x66, 0x6c}},
    {0xfb05, {0x73, 0x74, 0x0}},
    {0xfb06, {0x73, 0x74, 0x0}},
    {0xfb13, {0x574, 0x576, 0x0}},
    {0xfb14, {0x574, 0x565, 0x0}},
    {0xfb15, {0x574, 0x56b, 0x0}},
    {0xfb16, {0x57e, 0x576, 0x0}},
    {0xfb17, {0x574, 0x56d, 0x0}},
};
/* Fold tables: end */

static uint32_t read_utf8(const unsigned char **cursor, const unsigned char *end)
{
    const unsigned char *text = *cursor;
    unsigned first = *text++;
    *cursor = text;
    if (first < 0x80)
        return first;

    /* Preserve malformed bytes individually so unrelated labels stay distinct. */
    uint32_t invalid = 0x110000 + first;
    if (first < 0xc2 || first > 0xf4)
        return invalid;
    unsigned count = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
    if ((size_t)(end - text) < count)
        return invalid;
    uint32_t code = first & (0x7f >> (count + 1));
    for (unsigned i = 0; i < count; ++i)
    {
        if ((text[i] & 0xc0) != 0x80)
            return invalid;
        code = (code << 6) | (text[i] & 0x3f);
    }
    if ((count == 2 && code < 0x800) || (count == 3 && code < 0x10000) ||
        code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
        return invalid;
    *cursor = text + count;
    return code;
}

static bool label_space(uint32_t code)
{
    return code == ' ' || (code >= '\t' && code <= '\r') || code == 0x85 ||
           code == 0xa0 || code == 0x1680 || (code >= 0x2000 && code <= 0x200a) ||
           code == 0x2028 || code == 0x2029 || code == 0x202f ||
           code == 0x205f || code == 0x3000;
}

static struct label_span trimmed_label(const char *text, size_t size)
{
    const unsigned char *start = (const unsigned char *)text;
    const unsigned char *end = start + size;
    while (start < end)
    {
        const unsigned char *next = start;
        if (!label_space(read_utf8(&next, end)))
            break;
        start = next;
    }
    while (end > start)
    {
        const unsigned char *last = end - 1;
        while (last > start && (*last & 0xc0) == 0x80)
            --last;
        const unsigned char *next = last;
        if (!label_space(read_utf8(&next, end)) || next != end)
            break;
        end = last;
    }
    return (struct label_span) {start, end - start};
}

static struct label_span raw_label(const char *text)
{
    return (struct label_span) {(const unsigned char *)text, rb->strlen(text)};
}

static bool missing_label(struct label_span label)
{
    return !label.size ||
           (label.size == sizeof(UNTAGGED) - 1 &&
            !rb->strncasecmp((const char *)label.text, UNTAGGED, label.size));
}

struct fold_cursor {
    const unsigned char *next, *end;
    uint32_t pending[2];
};

static struct fold_cursor fold_label(struct label_span label)
{
    return (struct fold_cursor) {.next = label.text, .end = label.text + label.size};
}

static uint32_t next_folded(struct fold_cursor *cursor)
{
    if (cursor->pending[0])
    {
        uint32_t code = cursor->pending[0];
        cursor->pending[0] = cursor->pending[1];
        cursor->pending[1] = 0;
        return code;
    }
    if (cursor->next == cursor->end)
        return 0;

    uint32_t code = read_utf8(&cursor->next, cursor->end);
    if (code < 128)
        return code >= 'A' && code <= 'Z' ? code + ('a' - 'A') : code;

    size_t low = 0, high = ARRAYLEN(fold_ranges);
    while (low < high)
    {
        size_t mid = low + (high - low) / 2;
        const struct fold_range *range = &fold_ranges[mid];
        if (code < range->first)
            high = mid;
        else if (code > range->last)
            low = mid + 1;
        else if (range->step == 1 || ((code - range->first) & 1) == 0)
            return code + range->delta;
        else
            break;
    }

    low = 0;
    high = ARRAYLEN(fold_expansions);
    while (low < high)
    {
        size_t mid = low + (high - low) / 2;
        const struct fold_expansion *entry = &fold_expansions[mid];
        if (code < entry->code)
            high = mid;
        else if (code > entry->code)
            low = mid + 1;
        else
        {
            cursor->pending[0] = entry->folded[1];
            cursor->pending[1] = entry->folded[2];
            return entry->folded[0];
        }
    }
    return code;
}

static int compare_labels(struct label_span a, struct label_span b)
{
    struct fold_cursor left = fold_label(a), right = fold_label(b);
    for (;;)
    {
        uint32_t x = next_folded(&left), y = next_folded(&right);
        if (x != y)
            return x < y ? -1 : 1;
        if (!x)
            return 0;
    }
}

static bool next_composer_label(const char **cursor, struct label_span *label)
{
    while (*cursor)
    {
        const char *start = *cursor;
        const char *separator = rb->strchr(start, ';');
        size_t size = separator ? (size_t)(separator - start) : rb->strlen(start);
        *cursor = separator ? separator + 1 : NULL;
        *label = trimmed_label(start, size);
        if (!missing_label(*label))
            return true;
    }
    return false;
}

static bool composer_matches(const char *composer, const char *filter)
{
    struct label_span wanted = trimmed_label(filter, rb->strlen(filter));
    if (missing_label(wanted))
        return false;

    /* Older versions let users save the whole value, including any separators. */
    if (rb->strchr(filter, ';'))
        return !compare_labels(trimmed_label(composer, rb->strlen(composer)), wanted);

    struct label_span label;
    while (next_composer_label(&composer, &label))
        if (!compare_labels(label, wanted))
            return true;
    return false;
}

static bool station_matches(const struct station *station, long release_year, char *tag)
{
    if ((station->from || station->to) &&
        (release_year <= 0 || (station->from && release_year < station->from) ||
                              (station->to && release_year > station->to)))
        return false;
    if (station->genre[0] &&
        (!rb->tagcache_retrieve(&search, search.idx_id, tag_genre, tag, TAGCACHE_BUFSZ) ||
         !rb->strcmp(tag, UNTAGGED) || rb->strcasecmp(tag, station->genre)))
        return false;
    return !station->composer[0] ||
           (rb->tagcache_retrieve(&search, search.idx_id, tag_composer, tag, TAGCACHE_BUFSZ) &&
            composer_matches(tag, station->composer));
}
/* Shared matching: end */

static long indexing_event(long *refresh, const char *status, unsigned int count)
{
    if (!TIME_AFTER(*rb->current_tick, *refresh))
        return BUTTON_NONE;
    *refresh = *rb->current_tick + HZ / 8;
    rb->yield();
    if (pending < 0)
        return BUTTON_NONE;
    draw_tuning(status, count);
    if (settings[STANDARD_UI])
    {
        int action = rb->get_action(CONTEXT_LIST, TIMEOUT_NOBLOCK);
        if (action == SYS_USB_CONNECTED)
            return action;
        return action == ACTION_STD_CANCEL || action == ACTION_STD_MENU ? BUTTON_MENU : BUTTON_NONE;
    }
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

/* Shared playlist_index: begin */
static int station_scan_action(long *next_poll)
{
    long now = *rb->current_tick;
    if (!TIME_AFTER(now, *next_poll))
        return ACTION_NONE;
    *next_poll = now + MAX(1, HZ / 8);
    rb->yield();
    int action = rb->get_action(CONTEXT_STD, TIMEOUT_NOBLOCK);
    return action == ACTION_STD_CANCEL || action == ACTION_STD_MENU ||
           action == SYS_USB_CONNECTED ? action : ACTION_NONE;
}

static bool catalog_read(int fd, off_t offset, char *out, size_t size)
{
    if (rb->lseek(fd, offset, SEEK_SET) != offset)
        return false;
    ssize_t count = rb->read(fd, out, size);
    return count > 0 && rb->memchr(out, '\0', count) != NULL;
}

static void release_playlist_index(int band)
{
    uint16_t mask = 1u << band;
    if (!(playlist_bands & mask))
        return;
    for (unsigned int i = playlist_floor; i < capacity; ++i)
        if (library[i].bands & mask)
            library[i].bands = 0;
    playlist_bands &= ~mask;
}

static void compact_playlist_floor(void)
{
    while (playlist_floor < capacity && !library[playlist_floor].bands)
        ++playlist_floor;
}

static bool read_playlist_path(int track, char *out, size_t size)
{
    uint16_t membership = library[track].bands & playlist_bands;
    for (int band = FIRST_CUSTOM; band < BAND_COUNT; ++band)
    {
        if (!(membership & (1u << band)))
            continue;
        if (playlist_reader_band != band)
        {
            char filename[sizeof(RADIO_DIR) + 32];
            close_playlist_reader();
            playlist_filename(filename, sizeof(filename), band, true);
            playlist_reader = rb->open(filename, O_RDONLY);
            if (playlist_reader < 0)
                return false;
            playlist_reader_band = band;
        }
        return catalog_read(playlist_reader, library[track].offset, out, size);
    }
    return false;
}

static struct {
    int fd;
    unsigned int cursor, seen, staged;
    uint32_t offset;
    int action;
    const char *error;
} playlist_scan;

static unsigned int playlist_slot(void)
{
    while (playlist_scan.cursor > playlist_floor)
    {
        unsigned int index = --playlist_scan.cursor;
        if (!library[index].bands)
            return index;
    }
    if (playlist_floor == library_count)
        return capacity;
    playlist_scan.cursor = --playlist_floor;
    return playlist_floor;
}

static bool visit_playlist_path(const char *filename)
{
    /* The core also checks for cancel. Count every callback so a native
       cancellation cannot commit a partial list even if it returns success. */
    int action = rb->get_action(CONTEXT_STD, TIMEOUT_NOBLOCK);
    if (action == SYS_USB_CONNECTED || action == ACTION_STD_CANCEL || action == ACTION_STD_MENU)
    {
        playlist_scan.action = action;
        return false;
    }
    ++playlist_scan.seen;
    size_t size = rb->strlen(filename) + 1;
    if (!catalog_filename(filename, size) ||
        (rb->filetype_get_attr(filename) & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
        return true;

    uint32_t hash = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)filename; *p; ++p)
        hash = (hash ^ *p) * 16777619u;
    unsigned int slot = hash % capacity;
    unsigned int probes = 0;
    while (probes++ < capacity && candidates[slot] != UINT16_MAX)
    {
        unsigned int index = candidates[slot];
        if (library[index].artist == hash &&
            catalog_read(playlist_scan.fd, library[index].offset, path, sizeof(path)) &&
            !rb->strcmp(path, filename))
            return true;
        if (++slot == capacity)
            slot = 0;
    }
    if (!rb->file_exists(filename))
        return true;
    unsigned int index = playlist_slot();
    if (index == capacity || probes > capacity)
    {
        playlist_scan.error = "Not enough memory to index this playlist";
        return false;
    }
    if (rb->lseek(playlist_scan.fd, playlist_scan.offset, SEEK_SET) != (off_t)playlist_scan.offset ||
        rb->write(playlist_scan.fd, filename, size) != (ssize_t)size)
    {
        /* This slot may have just extended the initialized range. */
        library[index].bands = 0;
        playlist_scan.error = "Could not write playlist index";
        return false;
    }
    library[index] = (struct library_track){playlist_scan.offset, hash, TRACK_AVAILABLE, 0};
    playlist_scan.offset += size;
    candidates[slot] = index;
    ++playlist_scan.staged;
    return true;
}

static void finish_playlist_scan(int band, bool install)
{
    uint16_t mask = 1u << band;
    if (install)
    {
        release_playlist_index(band);
        playlist_bands |= mask;
    }
    for (unsigned int i = playlist_floor; i < capacity; ++i)
        if (library[i].bands == TRACK_AVAILABLE)
        {
            library[i].bands = install ? TRACK_AVAILABLE | mask : 0;
            library[i].artist = 0;
            library[i].played = ARTIST_UNREAD;
        }
    compact_playlist_floor();
    rb->remove(PLAYLIST_TEMP);
}

static bool scan_playlist(const struct station *station, int band)
{
    if (station->playlist[0] == '?')
    {
        notice("Choose a local playlist in Manage Stations");
        return false;
    }

    char source_buffer[sizeof(RADIO_DIR) + 32], line[MAX_PATH + 1];
    const char *source = playlist_source(station, band, source_buffer, sizeof(source_buffer));
    rb->memset(&playlist_scan, 0, sizeof(playlist_scan));
    playlist_scan.fd = -1;
    playlist_scan.cursor = capacity;
    unsigned int expected = 0;
    bool empty_managed = station->playlist[0] == '@' && !rb->file_exists(source);
    int fd = empty_managed ? -1 : rb->open_utf8(source, O_RDONLY);
    if (!empty_managed && fd < 0)
    {
        notice("Playlist file could not be opened");
        return false;
    }
    rb->splash(0, "Reading playlist…");
    if (fd >= 0)
    {
        int length;
        long poll = *rb->current_tick;
        while ((length = rb->read_line(fd, line, sizeof(line))) > 0)
        {
            playlist_scan.action = station_scan_action(&poll);
            if (playlist_scan.action)
                break;
            if (rb->strlen(line) == sizeof(line) - 1)
            {
                length = -1;
                break;
            }
            if (line[0] && line[0] != '#')
                ++expected;
        }
        rb->close(fd);
        if (playlist_scan.action == SYS_USB_CONNECTED)
            handle_usb(playlist_scan.action);
        if (playlist_scan.action || length < 0)
        {
            if (!playlist_scan.action)
                notice("Playlist contains a long or unreadable line");
            return false;
        }
    }
    playlist_scan.fd = rb->open(PLAYLIST_TEMP, O_RDWR | O_CREAT | O_TRUNC, 0666);
    if (playlist_scan.fd < 0)
    {
        notice("Could not write playlist index");
        return false;
    }
    rb->memset(candidates, 0xff, capacity * sizeof(*candidates));
    bool complete = !expected || rb->playlist_entries_iterate(source, NULL, visit_playlist_path);
    if (!complete || playlist_scan.action || playlist_scan.seen != expected)
    {
        rb->close(playlist_scan.fd);
        playlist_scan.fd = -1;
        finish_playlist_scan(band, false);
        if (playlist_scan.action == SYS_USB_CONNECTED)
            handle_usb(playlist_scan.action);
        else if (playlist_scan.error)
            notice(playlist_scan.error);
        return false;
    }
    return true;
}

static bool refresh_playlist(int band)
{
    if (!scan_playlist(&stations[band], band))
        return false;
    bool ok = rb->close(playlist_scan.fd) == 0;
    playlist_scan.fd = -1;
    if (playlist_reader_band == band)
        close_playlist_reader();
    char filename[sizeof(RADIO_DIR) + 32];
    playlist_filename(filename, sizeof(filename), band, true);
    if (ok && playlist_scan.staged && rb->rename(PLAYLIST_TEMP, filename) == 0)
    {
        finish_playlist_scan(band, true);
        stale_bands &= ~(1u << band);
        queues[band] = (struct station_queue){.last = -1};
        return true;
    }
    bool empty = playlist_scan.staged == 0;
    finish_playlist_scan(band, false);
    notice(empty ? "No playable tracks in this playlist" : "Could not save playlist index");
    return false;
}
/* Shared playlist_index: end */

static bool build_catalog(void)
{
    char filename[TAGCACHE_BUFSZ], tag[TAGCACHE_BUFSZ];
    uint32_t offset = 0;
    uint16_t tune_mask = stale_bands & ~playlist_bands & (1u << pending);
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
        if (library_count == playlist_floor)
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
    return (unsigned int)track < library_count ?
           catalog_read(catalog, library[track].offset, path, sizeof(path)) :
           read_playlist_path(track, path, sizeof(path));
}

static bool refresh_station(int band)
{
    const struct station *station = &stations[band];
    uint16_t mask = 1u << band;
    if (station->playlist[0])
        return refresh_playlist(band);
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

    release_playlist_index(band);
    compact_playlist_floor();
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
    bool playlist = playlist_bands & mask;
    unsigned int end = playlist ? capacity : library_count;
    for (unsigned int i = playlist ? playlist_floor : 0; i < end; ++i)
    {
        if (reset)
            library[i].played &= ~mask;
        if ((library[i].bands & mask) && !(library[i].played & mask))
            candidates[count++] = i;
    }
    return count;
}

static uint32_t track_artist(int track)
{
    struct library_track *entry = &library[track];
    if (entry->played & ARTIST_UNREAD)
    {
        entry->played &= ~ARTIST_UNREAD;
        if (read_path(track))
        {
            int fd = rb->open(path, O_RDONLY);
            if (fd >= 0)
            {
                if (rb->get_metadata(&probe, fd, path) && probe.artist)
                    entry->artist = artist_key(probe.artist);
                rb->close(fd);
            }
        }
    }
    return entry->artist;
}

static unsigned int candidate_at(unsigned int count, int last)
{
    unsigned int start = pick(count);
    if (last < 0 || count == 1)
        return start;

    uint32_t previous = settings[DIFFERENT_ARTIST] ? track_artist(last) : 0;
    if (candidates[start] != last &&
        (!previous || track_artist(candidates[start]) != previous))
        return start;

    /* A playlist can include unindexed files. Bound the number of additional
       headers read to avoid probing a whole album or playlist before tuning. */
    if ((unsigned int)last >= library_count && previous)
    {
        unsigned int fallback = start;
        unsigned int limit = MIN(count - 1, 16u);
        for (unsigned int step = 1; step <= limit; ++step)
        {
            unsigned int pos = (start + step) % count;
            int track = candidates[pos];
            if (track != last)
            {
                fallback = pos;
                if (track_artist(track) != previous)
                    return pos;
            }
        }
        return fallback;
    }

    unsigned int fallback = start, preferred = start;
    unsigned int alternatives = 0, different = 0;
    for (unsigned int pos = 0; pos < count; ++pos)
    {
        int track = candidates[pos];
        if (track == last)
            continue;
        if (pick(++alternatives) == 0)
            fallback = pos;
        if ((!previous || track_artist(track) != previous) &&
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
    standard_menu_dirty = true;
}

/* Shared live_dial: begin */
#define LIVE_MAX_TRACKS (2 * BATCH_SIZE)
#define LIVE_MAX_TICKS (30u * 60u * HZ)

static void park_live_station(void)
{
    if (!settings[LIVE_DIAL] || active < 0 || !now_path[0])
        return;
    struct station_queue *queue = &queues[active];
    if (position < 0 || position >= queue->length)
        return;
    queue->next = position;
    queue->off_air = true;
    queue->live_tick = (uint32_t)*rb->current_tick;
    queue->live_elapsed = elapsed;
    queue->live_duration = duration;
}

static void stop_live_dial(void)
{
    for (int band = 0; band < BAND_COUNT; ++band)
        if (queues[band].off_air)
        {
            ++queues[band].next;
            queues[band].off_air = false;
        }
}

static unsigned long track_length(int track)
{
    if (!read_path(track))
        return 0;
    int fd = rb->open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    bool valid = rb->get_metadata(&probe, fd, path);
    rb->close(fd);
    return valid ? probe.length : 0;
}

static void save_live_position(struct station_queue *queue, uint32_t now,
                               unsigned long start, unsigned long length)
{
    queue->live_tick = now;
    queue->live_elapsed = start;
    queue->live_duration = length;
}

static bool seek_live_station(int band, unsigned long *start)
{
    struct station_queue *queue = &queues[band];
    if (!settings[LIVE_DIAL] || band == active || !queue->off_air)
        return false;
    uint32_t now = (uint32_t)*rb->current_tick;
    uint32_t ticks = now - queue->live_tick;
    if (ticks <= LIVE_MAX_TICKS)
    {
        unsigned long remaining = (unsigned long)ticks * 1000 / HZ;
        unsigned long length = queue->live_duration;
        unsigned long elapsed_on_track = queue->live_elapsed;
        for (int skipped = 0; skipped < LIVE_MAX_TRACKS; ++skipped)
        {
            if (queue->next >= queue->length && !fill_queue(band))
                return true;
            if (!length)
                length = track_length(queue->track[queue->next]);
            elapsed_on_track = MIN(elapsed_on_track, length);
            unsigned long left = length - elapsed_on_track;
            if (remaining < left)
            {
                *start = elapsed_on_track + remaining;
                save_live_position(queue, now, *start, length);
                return true;
            }
            remaining -= left;
            queue->last = queue->track[queue->next++];
            elapsed_on_track = length = 0;
        }
    }

    /* A long gap can require too many slow-disk reads. Land on the next
       playable entry at a fresh position instead of blocking the tuner. */
    if (queue->next >= queue->length && !fill_queue(band))
        return true;
    unsigned long length = track_length(queue->track[queue->next]);
    *start = (length / 100) * (10 + pick(81));
    save_live_position(queue, now, *start, length);
    return true;
}
/* Shared live_dial: end */

static unsigned long random_elapsed(int track)
{
    unsigned long length = settings[RANDOM_POSITION] ? track_length(track) : 0;
    /* Keep at least 10% at each end. */
    return length < 10000 ? 0 : (length / 100) * (10 + pick(81));
}

static void start_at(int index, unsigned long start)
{
    position = index;
    clear_track();
    play_deadline = *rb->current_tick + 8 * HZ;
    station_id_playing = false;
    int physical = index + (jingle_index >= 0 && index >= jingle_index);
    rb->playlist_start(physical, start, 0);
}

/* Shared station_id: begin */
#define MAX_JINGLE_MS 15000ul

static bool supported_jingle(const char *filename)
{
    if (!catalog_filename(filename, rb->strlen(filename) + 1) ||
        (rb->filetype_get_attr(filename) & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
        return false;
    int fd = rb->open(filename, O_RDONLY);
    if (fd < 0)
        return false;
    bool ok = rb->get_metadata(&probe, fd, filename);
    rb->close(fd);
    return ok && probe.length && probe.length <= MAX_JINGLE_MS;
}

static bool play_after_id(void)
{
    if (!station_id_playing)
        return false;
    start_at(jingle_index, after_jingle_ms);
    return true;
}

static bool poll_station_id(int status)
{
    if (!station_id_playing)
        return false;
    if (status & AUDIO_STATUS_PAUSE)
        return true;
    if (status & AUDIO_STATUS_PLAY)
    {
        int physical = rb->playlist_get_display_index() - 1;
        if (physical > jingle_index)
        {
            if (after_jingle_ms)
                return play_after_id();
            station_id_playing = false;
            play_deadline = *rb->current_tick + 8 * HZ;
            return false;
        }
        if (physical == jingle_index && rb->audio_current_track())
            return true;
    }
    if (TIME_BEFORE(*rb->current_tick, play_deadline))
        return true;
    return play_after_id();
}

static bool write_queue_path(int fd, const char *filename)
{
    size_t size = rb->strlen(filename);
    return rb->write(fd, filename, size) == (ssize_t)size && rb->write(fd, "\n", 1) == 1;
}
/* Shared station_id: end */

static void restart_track(void)
{
    if (active < 0 || !now_path[0])
        return;

    /* A seamless rewind can leave the old audio playing from the PCM buffer. */
    bool paused = (rb->audio_status() & AUDIO_STATUS_PAUSE) != 0;
    start_at(position, 0);
    if (paused)
        rb->audio_pause();
}

static bool start_queue(int band, bool surprise, bool tuning)
{
    struct station_queue *queue = &queues[band];
    unsigned long start = 0;
    if (queue->next >= queue->length && !fill_queue(band))
    {
        notice("No playable tracks match this station");
        return false;
    }

    bool live = seek_live_station(band, &start);
    if (queue->next >= queue->length)
    {
        notice("No playable tracks match this station");
        return false;
    }

    const char *jingle = stations[band].jingle;
    int id_position = tuning && settings[STATION_IDS] && jingle[0] &&
                      queue->length < rb->global_settings->max_files_in_playlist &&
                      supported_jingle(jingle) ? queue->next : -1;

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
        if ((i == id_position && !write_queue_path(fd, jingle)) ||
            !read_path(queue->track[i]) || !write_queue_path(fd, path))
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
    if (surprise && !live)
        start = random_elapsed(queue->track[queue->next]);

    rb->audio_stop();
    if (!repeat_overridden)
    {
        saved_repeat = rb->global_settings->repeat_mode;
        repeat_overridden = true;
        rb->global_settings->repeat_mode = REPEAT_OFF;
    }
    if (rb->playlist_create(RADIO_DIR, file) < 0 ||
        rb->playlist_amount() != queue->length + (id_position >= 0))
    {
        active = -1;
        clear_track();
        restore_repeat();
        notice("Rockbox could not load the radio queue");
        return false;
    }

    active = band;
    queue->off_air = false;
    batch_has_played = false;
    message = NULL;
    jingle_index = id_position;
    if (jingle_index < 0)
        start_at(queue->next, start);
    else
    {
        position = -1;
        clear_track();
        after_jingle_ms = start;
        station_id_playing = true;
        play_deadline = *rb->current_tick + 8 * HZ;
        rb->playlist_start(jingle_index, 0, 0);
    }
    return true;
}

static bool load_queue(int band, bool surprise, bool tuning)
{
    uint16_t mask = 1u << band;
    if (!(stale_bands & mask))
        return start_queue(band, surprise, tuning);

    bool playlist_changed = stations[band].playlist[0] || (playlist_bands & mask);
    struct station_queue previous = queues[band];
    if (!refresh_station(band))
        return false;
    if (start_queue(band, surprise, tuning))
        return true;
    if (active == band && !playlist_changed)
    {
        /* A failed retune leaves the current Rockbox playlist running. */
        queues[band] = previous;
        stale_bands |= mask;
    }
    else if (active == band)
    {
        active = -1;
        clear_track();
        restore_repeat();
    }
    return false;
}

static void begin_tune(int band, bool surprise)
{
    open_player();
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

static void capture_track(void);

static void tune(void)
{
    draw_tuning(catalog_ready ? "TUNING" : "INDEXING TRACKS", 0);
    if (!stations[pending].playlist[0] && !build_catalog())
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
    if (active >= 0)
        capture_track();
    remember_position();
    if (band != active)
        park_live_station();
    queues[band].failed_batches = 0;
    if (load_queue(band, pending_surprise, true))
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

static int music_display_index(void)
{
    int index = rb->playlist_get_display_index() - 1;
    return index - (jingle_index >= 0 && index > jingle_index);
}

static void capture_track(void)
{
    if (station_id_playing)
        return;
    struct mp3entry *id3 = rb->audio_current_track();
    if (!id3 || !id3->path[0])
        return;

    struct station_queue *queue = &queues[active];
    int index = music_display_index();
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
        standard_menu_dirty = true;
    }
    elapsed = id3->elapsed;
    duration = id3->length;
    batch_has_played = true;
    queue->failed_batches = 0;
}

static void leave_station(const char *reason)
{
    active = -1;
    station_id_playing = false;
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
    /* A source edit or a saved song takes effect on the next retune.
       Keep the current index valid while this batch and station are playing. */
    bool changed_source = (stale_bands & (1u << band)) &&
                          ((playlist_bands & (1u << band)) || stations[band].playlist[0]);
    if (!(changed_source ? start_queue(band, false, false) : load_queue(band, false, false)))
        leave_station(NULL);
}

static void poll_audio(void)
{
    if (active < 0)
        return;

    int status = rb->audio_status();
    if (poll_station_id(status))
        return;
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
    int index = music_display_index();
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
    vp.bg_pattern = theme_color(THEME_BACKGROUND);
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
    rb->lcd_set_foreground(theme_color(THEME_PANEL));
    rb->lcd_fillrect(16, 42, 288, 39);
    label(24, 48, theme_color(THEME_ACCENT), band >= 0 ? stations[band].name : "NO STATION");
    if (band >= 0)
        label(24, 63, theme_color(THEME_MUTED), is_era(band) ? "CUSTOM ERA FM" : frequency);
    label(238, 48, theme_color(THEME_HIGHLIGHT), paused ? "PAUSED" : station_id_playing && active >= 0 ? "STATION ID" : playing ? "ON AIR" :
          active >= 0 ? "LOADING" : "STANDBY");
    if (is_era(band))
        label(238, 63, theme_color(THEME_MUTED), frequency);

    if (message)
    {
        label(24, 101, theme_color(THEME_HIGHLIGHT), message);
        if (active < 0)
            label(24, 120, theme_color(THEME_MUTED), "SELECT to choose a station");
    }
    else if (now_path[0])
    {
        label(24, 91, theme_color(THEME_MUTED), "NOW PLAYING");
        draw_track(105, theme_color(THEME_TEXT), title);
        draw_track(120, theme_color(THEME_ACCENT), artist);
        draw_track(135, theme_color(THEME_MUTED), album);
    }
    else
    {
        label(24, 101, theme_color(THEME_MUTED), active >= 0 ? "Waiting for audio..." : "SELECT to choose a station");
    }

    unsigned int phase = (unsigned long)*rb->current_tick / (HZ / 12);
    for (int i = 0; i < 24; ++i)
    {
        int h = playing ? 3 + ((phase * (i % 3 + 1) + i * i) % 12) : 1;
        rb->lcd_set_foreground(i % 6 == 5 ? theme_color(THEME_HIGHLIGHT) : playing ? theme_color(THEME_ACCENT) : theme_color(THEME_RULE));
        rb->lcd_fillrect(24 + i * 11, 171 - h, 7, h);
    }
    rb->lcd_set_foreground(theme_color(THEME_RULE));
    rb->lcd_fillrect(24, 180, 264, 2);
    if (duration)
    {
        char time[52];
        unsigned long seconds = elapsed / 1000, total = duration / 1000;
        unsigned long part = duration / 264 + 1;
        rb->lcd_set_foreground(theme_color(THEME_ACCENT));
        rb->lcd_fillrect(24, 180, MIN(264ul, elapsed / part), 2);
        rb->snprintf(time, sizeof(time), "%lu:%02lu / %lu:%02lu",
                     seconds / 60, seconds % 60, total / 60, total % 60);
        label(24, 189, theme_color(THEME_MUTED), time);
        if (year > 0)
        {
            rb->snprintf(time, sizeof(time), "%d", year);
            label(264, 189, theme_color(THEME_MUTED), time);
        }
    }
    label(16, 205, theme_color(THEME_MUTED), "PLAY  Pause / Resume");
    label(16, 224, theme_color(THEME_MUTED), "<< Restart  >> Next  SELECT Stations  MENU Exit");
    rb->lcd_update();
}

/* Shared names: begin */
static bool has_text(const char *text)
{
    return trimmed_label(text, rb->strlen(text)).size != 0;
}

static bool has_filters(const struct station *station)
{
    return station->playlist[0] || station->from || station->to ||
           has_text(station->genre) || has_text(station->composer);
}

static size_t append_name(char *name, struct label_span label, size_t budget)
{
    size_t size = MIN(label.size, budget);
    while (size && size < label.size && (label.text[size] & 0xc0) == 0x80)
        --size;
    while (size && label.text[size - 1] == ' ')
        --size;
    rb->memcpy(name, label.text, size);
    name[size] = '\0';
    return size;
}

static void suggest_name(char *name)
{
    if (draft.playlist[0])
    {
        const char *source = draft.playlist;
        if (source[0] == '@')
            rb->strlcpy(name, "My Playlist FM", STATION_NAME_SIZE);
        else if (source[0] == '?')
            rb->strlcpy(name, "Playlist FM", STATION_NAME_SIZE);
        else
        {
            const char *slash = rb->strrchr(source, '/');
            const char *base = slash ? slash + 1 : source;
            const char *extension = rb->strrchr(base, '.');
            struct label_span stem = trimmed_label(base, extension ? (size_t)(extension - base) : rb->strlen(base));
            if (!append_name(name, stem, STATION_NAME_SIZE - 1))
                rb->strlcpy(name, "Playlist FM", STATION_NAME_SIZE);
        }
        return;
    }

    char years[20] = "";
    if (draft.from && draft.to && draft.from != draft.to)
        rb->snprintf(years, sizeof(years), "%u-%u", (unsigned)draft.from, (unsigned)draft.to);
    else if (draft.from && draft.to)
        rb->snprintf(years, sizeof(years), "%u", (unsigned)draft.from);
    else if (draft.from)
        rb->snprintf(years, sizeof(years), "From %u", (unsigned)draft.from);
    else if (draft.to)
        rb->snprintf(years, sizeof(years), "Through %u", (unsigned)draft.to);

    struct label_span composer = trimmed_label(draft.composer, rb->strlen(draft.composer));
    struct label_span genre = trimmed_label(draft.genre, rb->strlen(draft.genre));
    if (!composer.size && !genre.size)
    {
        rb->snprintf(name, STATION_NAME_SIZE, "%s FM", years[0] ? years : "Library");
        return;
    }

    char suffix[24];
    if (years[0])
        rb->snprintf(suffix, sizeof(suffix), " %s%s", years, composer.size ? "" : " FM");
    else
        rb->strlcpy(suffix, composer.size ? "" : " FM", sizeof(suffix));

    size_t available = STATION_NAME_SIZE - 1 - rb->strlen(suffix);
    size_t written;
    if (composer.size && genre.size)
    {
        size_t genre_room = MIN(genre.size, (available - 3) / 3);
        written = append_name(name, composer, available - 3 - genre_room);
        rb->memcpy(name + written, " / ", 3);
        written += 3;
        written += append_name(name + written, genre, available - written);
    }
    else
        written = append_name(name, composer.size ? composer : genre, available);
    rb->strlcpy(name + written, suffix, STATION_NAME_SIZE - written);
}
/* Shared names: end */

/* Shared file_browser: begin */
static bool browse_file(char *selection, size_t size, int filter, char *heading,
                        enum themable_icons icon,
                        bool (*show_item)(char *, int, struct tree_context *), const char *root)
{
    struct browse_context browse = {
        .dirfilter = filter,
        .flags = BROWSE_SELECTONLY | BROWSE_NO_CONTEXT_MENU | BROWSE_DIRFILTER,
        .callback_show_item = show_item,
        .title = heading,
        .icon = icon,
        .root = root,
        .buf = selection,
        .bufsize = size,
    };
    rb->rockbox_browse(&browse);
    return browse.flags & BROWSE_SELECTED;
}
/* Shared file_browser: end */

/* Shared station_id_editor: begin */
static const char *jingle_label(void)
{
    const char *slash = rb->strrchr(draft.jingle, '/');
    return slash ? slash + 1 : "Off";
}

static bool show_jingle(char *unused, int attr, struct tree_context *tree)
{
    (void)unused;
    (void)tree;
    return (attr & ATTR_DIRECTORY) || (attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO;
}

static void edit_jingle(void)
{
    const char *const options[] = {"Choose audio file…", "Remove jingle"};
    int row = show_text_list("Station ID", options, ARRAYLEN(options), 0);
    if (row == 1)
        draft.jingle[0] = '\0';
    else if (row == 0)
    {
        char filename[MAX_PATH];
        if (!browse_file(filename, sizeof(filename), SHOW_MUSIC, "Choose jingle", Icon_Audio, show_jingle, "/"))
            return;
        if (supported_jingle(filename))
            rb->strlcpy(draft.jingle, filename, sizeof(draft.jingle));
        else
            notice("Choose a supported audio file up to 15 seconds");
    }
}
/* Shared station_id_editor: end */

/* Shared pack_format: begin */
static bool write_pack_text(int fd, const char *text)
{
    size_t size = rb->strlen(text);
    uint8_t bytes[] = {size, size >> 8};
    return rb->write(fd, bytes, 2) == 2 && rb->write(fd, text, size) == (ssize_t)size;
}

static bool read_pack_text(int fd, char *text, size_t room)
{
    uint8_t bytes[2];
    if (rb->read(fd, bytes, 2) != 2)
        return false;
    size_t size = bytes[0] | (bytes[1] << 8);
    if (size >= room || rb->read(fd, text, size) != (ssize_t)size || rb->memchr(text, '\0', size))
        return false;
    text[size] = '\0';
    return true;
}

static bool write_pack_station(int fd, const struct station *station)
{
    uint8_t record[] = {station->from, station->from >> 8, station->to, station->to >> 8,
                        station->visible, station->playlist[0] != '\0'};
    return rb->write(fd, record, sizeof(record)) == sizeof(record) &&
           write_pack_text(fd, station->name) && write_pack_text(fd, station->genre) &&
           write_pack_text(fd, station->composer);
}

static bool read_pack_station(int fd, struct station *station)
{
    uint8_t record[6];
    rb->memset(station, 0, sizeof(*station));
    if (rb->read(fd, record, sizeof(record)) != sizeof(record) || record[4] > 1 || record[5] > 1 ||
        !read_pack_text(fd, station->name, sizeof(station->name)) || !station->name[0] ||
        !read_pack_text(fd, station->genre, sizeof(station->genre)) ||
        !read_pack_text(fd, station->composer, sizeof(station->composer)))
        return false;
    station->from = record[0] | (record[1] << 8);
    station->to = record[2] | (record[3] << 8);
    station->visible = record[4];
    if (record[5])
    {
        station->from = station->to = 0;
        station->genre[0] = station->composer[0] = '\0';
        station->playlist[0] = '?';
    }
    return valid_years(station);
}

static bool pack_at_end(int fd)
{
    char extra;
    return rb->read(fd, &extra, 1) == 0;
}
/* Shared pack_format: end */

/* Shared packs: begin */
#define PACK_DIR "/Radio Packs"
#define PACK_TEMP RADIO_DIR "/export.tmp"
#define PACK_EXTENSION ".rrpack"
enum pack_kind { PACK_STATIONS = 'S', PACK_THEME = 'T' };

static bool pack_path(const char *name)
{
    const char *suffix = rb->strrchr(name, '.');
    return suffix && !rb->strcasecmp(suffix, PACK_EXTENSION);
}

static bool show_pack(char *name, int attr, struct tree_context *tree)
{
    (void)tree;
    return (attr & ATTR_DIRECTORY) || pack_path(name);
}

static void export_pack(enum pack_kind kind)
{
    int count = 0;
    if (kind == PACK_STATIONS)
    {
        for (int band = FIRST_CUSTOM; band < BAND_COUNT; ++band)
            count += stations[band].name[0] != '\0';
        if (!count)
        {
            notice("Create a custom station before exporting");
            return;
        }
    }
    rb->mkdir(PACK_DIR);
    char filename[64];
    int number = 1;
    for (; number <= 99; ++number)
    {
        rb->snprintf(filename, sizeof(filename), PACK_DIR "/%s-%02d" PACK_EXTENSION,
                     kind == PACK_STATIONS ? "Stations" : "Theme", number);
        if (!rb->file_exists(filename))
            break;
    }
    if (number > 99)
    {
        notice("Radio Packs folder is full");
        return;
    }
    int fd = rb->open(PACK_TEMP, O_CREAT | O_TRUNC | O_WRONLY, 0666);
    if (fd < 0)
    {
        notice("Could not create pack");
        return;
    }
    uint8_t header[] = {'R', 'R', 'P', '1', kind, count};
    bool ok = rb->write(fd, header, sizeof(header)) == sizeof(header);
    if (kind == PACK_STATIONS)
    {
        for (int band = FIRST_CUSTOM; band < BAND_COUNT && ok; ++band)
            if (stations[band].name[0])
                ok = write_pack_station(fd, &stations[band]);
    }
#ifdef HAVE_LCD_COLOR
    else
    {
        const uint8_t payload[] = {tuner_theme.id,
            tuner_theme.accent[0], tuner_theme.accent[1], tuner_theme.accent[2],
            tuner_theme.tint[0], tuner_theme.tint[1], tuner_theme.tint[2]};
        ok = ok && rb->write(fd, payload, sizeof(payload)) == sizeof(payload);
    }
#endif
    if (rb->close(fd) < 0)
        ok = false;
    if (ok && rb->rename(PACK_TEMP, filename) == 0)
        rb->splashf(2 * HZ, "Saved %s", filename);
    else
    {
        rb->remove(PACK_TEMP);
        notice("Could not save pack to Radio Packs");
    }
}

static void import_stations(int fd, unsigned int count)
{
    uint16_t mask = 0;
    unsigned int free_slots = 0;
    for (int band = FIRST_CUSTOM; band < BAND_COUNT && free_slots < count; ++band)
        if (!stations[band].name[0])
        {
            mask |= 1u << band;
            ++free_slots;
        }
    if (!count || count > CUSTOM_STATIONS || count > capacity * sizeof(*candidates) / sizeof(struct station))
    {
        rb->close(fd);
        notice("Invalid pack or too large for this player");
        return;
    }
    if (free_slots < count)
    {
        rb->close(fd);
        notice("Not enough free custom station slots");
        return;
    }
    /* The candidate buffer is idle while the import menu is open. */
    struct station *entries = (struct station *)candidates;
    bool ok = true;
    for (unsigned int i = 0; i < count && ok; ++i)
        ok = read_pack_station(fd, &entries[i]);
    ok = ok && pack_at_end(fd);
    rb->close(fd);
    if (!ok)
    {
        notice("Invalid or incomplete station pack");
        return;
    }
    char confirm[32];
    rb->snprintf(confirm, sizeof(confirm), "Import %u %s", count, count == 1 ? "station" : "stations");
    const char *const options[] = {"Cancel", confirm};
    if (show_text_list("Station pack", options, ARRAYLEN(options), 0) != 1)
        return;
    if (!save_station_set(mask, entries))
    {
        notice("Could not save imported stations");
        return;
    }
    const struct station *entry = entries;
    for (int band = FIRST_CUSTOM; band < BAND_COUNT; ++band)
        if (mask & (1u << band))
            stations[band] = *entry++;
    stale_bands |= mask;
    notice("Stations imported");
}

#ifdef HAVE_LCD_COLOR
static void import_theme(int fd, unsigned int count)
{
    uint8_t payload[7];
    bool ok = count == 0 && rb->read(fd, payload, sizeof(payload)) == sizeof(payload) &&
              payload[0] < THEME_COUNT && pack_at_end(fd);
    rb->close(fd);
    if (!ok)
    {
        notice("Invalid or incomplete theme pack");
        return;
    }
    const char *const options[] = {"Cancel", theme_names[payload[0]]};
    if (show_text_list("Apply theme pack?", options, ARRAYLEN(options), 0) == 1)
    {
        struct theme_config config = {payload[0], {payload[1], payload[2], payload[3]},
                                      {payload[4], payload[5], payload[6]}};
        if (save_theme(&config))
            notice("Theme imported");
    }
}
#endif

static void import_pack(enum pack_kind kind)
{
    char filename[MAX_PATH];
    if (!browse_file(filename, sizeof(filename), SHOW_ALL, "Choose pack", Icon_Plugin, show_pack, "/"))
        return;
    int fd = pack_path(filename) ? rb->open(filename, O_RDONLY) : -1;
    uint8_t header[6];
    if (fd < 0 || rb->read(fd, header, sizeof(header)) != sizeof(header) ||
        rb->memcmp(header, "RRP1", 4) || header[4] != kind)
    {
        if (fd >= 0)
            rb->close(fd);
        notice("File is not the selected type of Radio pack");
        return;
    }
    if (kind == PACK_STATIONS)
        import_stations(fd, header[5]);
#ifdef HAVE_LCD_COLOR
    else
        import_theme(fd, header[5]);
#endif
}

static void open_packs(void)
{
    static const char *const options[] = {
        "Export station pack", "Import station pack",
#ifdef HAVE_LCD_COLOR
        "Export theme pack", "Import theme pack",
#endif
    };
    switch (show_text_list("Packs", options, ARRAYLEN(options), 0))
    {
    case 0: export_pack(PACK_STATIONS); break;
    case 1: import_pack(PACK_STATIONS); break;
#ifdef HAVE_LCD_COLOR
    case 2: export_pack(PACK_THEME); break;
    case 3: import_pack(PACK_THEME); break;
#endif
    }
}
/* Shared packs: end */

static bool has_playlist_target(void);

static const char *source_label(void)
{
    if (!draft.playlist[0])
        return "Music database";
    if (draft.playlist[0] == '@')
        return "My own playlist";
    if (draft.playlist[0] == '?')
        return "Choose local playlist";
    const char *slash = rb->strrchr(draft.playlist, '/');
    return slash ? slash + 1 : draft.playlist;
}

static void open_menu(enum radio_screen view, int focus)
{
    screen = view;
    menu_count = 0;
    standard_menu_dirty = true;
    if (view == LIST_PLAYER)
    {
        const int rows[] = {CHOOSE_STATION, PLAY_PAUSE, NOW_PLAYING, SKIP_TRACK, RESTART_TRACK,
                            MANAGE_STATIONS, OPEN_SETTINGS};
        rb->memcpy(menu_items, rows, sizeof(rows));
        menu_count = ARRAYLEN(rows);
        if (has_playlist_target())
            menu_items[menu_count++] = SAVE_TO_STATION;
        menu_items[menu_count++] = EXIT_RADIO;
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
        if (!settings[STANDARD_UI])
        {
            menu_items[menu_count++] = OPEN_SETTINGS;
            menu_items[menu_count++] = MANAGE_STATIONS;
            if (has_playlist_target())
                menu_items[menu_count++] = SAVE_TO_STATION;
            menu_items[menu_count++] = EXIT_RADIO;
        }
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
    else if (view == NAME_OPTIONS)
    {
        menu_items[menu_count++] = USE_SUGGESTION;
        menu_items[menu_count++] = OWN_NAME;
    }
    else if (view == EDIT)
    {
        menu_items[menu_count++] = EDIT_NAME;
        if (!draft.playlist[0])
            for (int item = FROM_YEAR; item <= COMPOSER; ++item)
                menu_items[menu_count++] = item;
        if (edit_band >= FIRST_CUSTOM)
            menu_items[menu_count++] = STATION_SOURCE;
        menu_items[menu_count++] = VISIBLE;
        menu_items[menu_count++] = EDIT_JINGLE;
        menu_items[menu_count++] = PREVIEW_STATION;
        menu_items[menu_count++] = SAVE_STATION;
        if (stations[edit_band].name[0])
            menu_items[menu_count++] = RESET_DELETE;
    }
    else
    {
        for (int i = 0; i < SAVED_BAND; ++i)
            menu_items[menu_count++] = i;
        if (view == SETTINGS)
        {
            settings_start_standard = settings[STANDARD_UI];
            menu_items[menu_count++] = STATION_IDS;
            menu_items[menu_count++] = PACKS;
            menu_items[menu_count++] = LIVE_DIAL;
            menu_items[menu_count++] = STANDARD_UI;
            menu_items[menu_count++] = TUNER_THEME;
        }
    }
    selected = 0;
    for (int i = 0; i < menu_count; ++i)
        if (menu_items[i] == focus)
            selected = i;
}

static void open_player(void)
{
    if (settings[STANDARD_UI])
        open_menu(LIST_PLAYER, CHOOSE_STATION);
    else
        screen = RADIO;
}

static const char *interface_label(void)
{
    return settings[STANDARD_UI] ? "Standard list" : "Retro tuner";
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
    case SAVE_TO_STATION: return "Save song to station";
    case CHOOSE_STATION: return "Stations";
    case PLAY_PAUSE: return "Play / Pause";
    case NOW_PLAYING: return "Now playing";
    case SKIP_TRACK: return "Skip track";
    case RESTART_TRACK: return "Restart track";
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
    vp.fg_pattern = highlighted ? theme_color(THEME_HIGHLIGHT) : theme_color(THEME_MUTED);
    vp.bg_pattern = highlighted ? theme_color(THEME_PANEL) : theme_color(THEME_BACKGROUND);
    rb->lcd_set_viewport(&vp);
    rb->lcd_putsxy(0, 0, value);
    rb->lcd_set_viewport(NULL);
}

static void draw_menu(void)
{
    frame(screen == SETTINGS ? "SETTINGS" : screen == MANAGE ? "MANAGE STATIONS" :
          screen == EDIT ? (stations[edit_band].name[0] ? "EDIT STATION" : "NEW STATION") :
          screen == NAME_OPTIONS ? "STATION NAME" :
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
        unsigned color = highlighted ? theme_color(THEME_HIGHLIGHT) : theme_color(THEME_TEXT);
        if (highlighted)
        {
            rb->lcd_set_foreground(theme_color(THEME_PANEL));
            rb->lcd_fillrect(16, y, 288, 18);
            rb->lcd_set_foreground(theme_color(THEME_HIGHLIGHT));
            rb->lcd_fillrect(16, y, 2, 18);
        }

        const char *text, *value = NULL;
        char number[16];
        int value_x = 228;
        if (screen == SETTINGS)
        {
            if (item == PACKS)
                text = "Packs";
            else if (item == TUNER_THEME || item == STANDARD_UI)
            {
                text = item == TUNER_THEME ? "Tuner theme" : "Interface";
                value_x = 160;
                value = item == TUNER_THEME ? theme_names[tuner_theme.id] : interface_label();
            }
            else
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
        }
        else if (screen == EDIT)
        {
            value_x = 120;
            text = item <= VISIBLE ? edit_label[item] : item == STATION_SOURCE ? "Source" :
                   item == EDIT_JINGLE ? "Station ID" :
                   item == PREVIEW_STATION ? "Preview station" :
                   item == SAVE_STATION ? "Save station" :
                   edit_band < FIRST_CUSTOM ? "Restore preset defaults" : "Delete station";
            switch (item)
            {
            case EDIT_NAME:
                value = draft.name[0] ? draft.name : has_filters(&draft) ? suggestion : "Automatic";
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
            case STATION_SOURCE: value = source_label(); break;
            case EDIT_JINGLE: value = jingle_label(); break;
            }
        }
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
        label(26, 101, theme_color(THEME_MUTED), "Suggested name");
        label(26, 116, theme_color(THEME_ACCENT), suggestion);
    }
    if (menu_count > MENU_ROWS)
    {
        int height = 158 * MENU_ROWS / menu_count;
        int offset = (158 - height) * first / (menu_count - MENU_ROWS);
        rb->lcd_set_foreground(theme_color(THEME_RULE));
        rb->lcd_fillrect(307, 40, 2, 158);
        rb->lcd_set_foreground(theme_color(THEME_MUTED));
        rb->lcd_fillrect(307, 40 + offset, 2, height);
    }
    if (message)
        label(16, 204, theme_color(THEME_HIGHLIGHT), message);
    label(16, 224, theme_color(THEME_MUTED), screen == SETTINGS ? "WHEEL Move   << / >> Adjust   MENU Back" :
                                            "WHEEL Move   SELECT Choose   MENU Back");
    rb->lcd_update();
}

static const char *standard_row(int row, void *data, char *line, size_t size)
{
    (void)data;
    int item = menu_items[row];
    if (screen == SETTINGS)
    {
        if (item == PACKS)
            return "Packs";
        if (item == STANDARD_UI || item == TUNER_THEME)
            rb->snprintf(line, size, "%s: %s", item == STANDARD_UI ? "Interface" : "Tuner theme",
                         item == STANDARD_UI ? interface_label() : theme_names[tuner_theme.id]);
        else if (item == DELAY_MIN || item == DELAY_MAX)
            rb->snprintf(line, size, "%s: %u s", setting_label[item], (unsigned)settings[item]);
        else
            rb->snprintf(line, size, "%s: %s", setting_label[item], settings[item] ? "On" : "Off");
        return line;
    }
    if (screen == EDIT)
    {
        const char *name = item <= VISIBLE ? edit_label[item] : item == EDIT_JINGLE ? "Station ID" : "Source";
        const char *value = "Any";
        char number[16], suggestion[STATION_NAME_SIZE];
        switch (item)
        {
        case EDIT_NAME:
            suggest_name(suggestion);
            value = draft.name[0] ? draft.name : has_filters(&draft) ? suggestion : "Automatic";
            break;
        case FROM_YEAR:
        case TO_YEAR:
        {
            unsigned bound = item == FROM_YEAR ? draft.from : draft.to;
            if (bound)
            {
                rb->snprintf(number, sizeof(number), "%u", bound);
                value = number;
            }
            break;
        }
        case GENRE: value = draft.genre[0] ? draft.genre : "Any"; break;
        case COMPOSER: value = draft.composer[0] ? draft.composer : "Any"; break;
        case VISIBLE: value = draft.visible ? "Yes" : "No"; break;
        case STATION_SOURCE: value = source_label(); break;
        case EDIT_JINGLE: value = jingle_label(); break;
        case PREVIEW_STATION: return "Preview station";
        case SAVE_STATION: return "Save station";
        case RESET_DELETE: return edit_band < FIRST_CUSTOM ? "Restore preset defaults" : "Delete station";
        }
        rb->snprintf(line, size, "%s: %s", name, value);
        return line;
    }
    if (screen == NAME_OPTIONS)
        return item == USE_SUGGESTION ? "Use suggestion" : "Enter my own";
    if (screen == LIST_PLAYER && item == NOW_PLAYING && station_id_playing && active >= 0)
        return "Station ID";
    if (screen == LIST_PLAYER && item == NOW_PLAYING && now_path[0])
    {
        rb->snprintf(line, size, "Now playing: %s", title);
        return line;
    }
    if (screen == MANAGE && item < BAND_COUNT && !stations[item].visible)
    {
        rb->snprintf(line, size, "%s (hidden)", stations[item].name);
        return line;
    }
    return menu_text(item);
}

static void draw_standard_menu(void)
{
    if (message && shown_message_until != message_until)
    {
        shown_message_until = message_until;
        rb->splash(HZ, message);
    }
    const char *heading;
    switch (screen)
    {
    case LIST_PLAYER: heading = active >= 0 ? stations[active].name : "Rockbox Radio"; break;
    case SETTINGS: heading = "Settings"; break;
    case MANAGE: heading = "Manage Stations"; break;
    case EDIT: heading = stations[edit_band].name[0] ? "Edit station" : "New station"; break;
    case NAME_OPTIONS: heading = "Station name"; break;
    case ERAS: heading = "Custom Era FM"; break;
    default: heading = "Stations"; break;
    }
    rb->gui_synclist_init(&standard_menu, standard_row, NULL, false, 1, NULL);
    rb->gui_synclist_set_title(&standard_menu, heading, Icon_NOICON);
    rb->gui_synclist_set_nb_items(&standard_menu, menu_count);
    rb->gui_synclist_select_item(&standard_menu, selected);
    rb->gui_synclist_draw(&standard_menu);
    standard_menu_dirty = false;
}

static void use_standard_view(bool enabled)
{
    if (enabled == standard_view)
        return;
    standard_view = enabled;
    if (enabled)
    {
        rb->lcd_set_backdrop(system_backdrop);
        FOR_NB_SCREENS(i)
            rb->viewportmanager_theme_enable(i, true, NULL);
        standard_menu_dirty = true;
    }
    else
    {
        FOR_NB_SCREENS(i)
            rb->viewportmanager_theme_undo(i, false);
        rb->lcd_set_backdrop(NULL);
    }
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
                rb->lcd_set_foreground(theme_color(THEME_PANEL));
                rb->lcd_fillrect(x - 9, 94, 24, 24);
            }
            label(x, 101, highlighted ? theme_color(THEME_HIGHLIGHT) : theme_color(THEME_TEXT), digit);
        }
        label(24, 137, theme_color(THEME_MUTED), "0000 means no year limit");
        label(16, 205, theme_color(THEME_MUTED), "WHEEL Change digit    << / >> Move");
        label(16, 224, theme_color(THEME_MUTED), "SELECT Set year      MENU Cancel");
    }
    else
    {
        frame("DELETE STATION");
        label(24, 74, theme_color(THEME_HIGHLIGHT), stations[edit_band].name);
        label(24, 100, theme_color(THEME_TEXT), "Delete this station?");
        label(16, 224, theme_color(THEME_MUTED), "SELECT Delete        MENU Cancel");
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
    message = NULL;
    open_menu(EDIT, EDIT_NAME);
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

/* Shared picker: begin */
struct tag_picker {
    uint16_t *items;
    size_t tail;
    unsigned count, slots;
};

static const char *picker_label(uint16_t offset)
{
    return (const char *)candidates + offset;
}

static const char *tag_choice(int item, void *data, char *buffer, size_t size)
{
    const struct tag_picker *picker = data;
    (void)buffer;
    (void)size;
    if (item == 0)
        return "Any";
    if (item == 1)
        return "Type a tag...";
    return picker_label(picker->items[item - 2]);
}

static int modal_list_event(int action, struct gui_synclist *list)
{
    (void)list;
    if (action == ACTION_STD_MENU)
        return ACTION_STD_CANCEL;
    if (action != SYS_USB_CONNECTED)
        return action;
    handle_usb(action);
    return ACTION_STD_CANCEL;
}

static bool add_picker_label(struct tag_picker *picker, struct label_span label)
{
    unsigned slot = 0;
    if (picker->slots)
    {
        struct fold_cursor cursor = fold_label(label);
        uint32_t hash = 2166136261u, code;
        while ((code = next_folded(&cursor)))
            hash = (hash ^ code) * 16777619u;
        slot = hash & (picker->slots - 1);
        while (candidates[slot])
        {
            if (!compare_labels(raw_label(picker_label(candidates[slot])), label))
                return true;
            slot = (slot + 1) & (picker->slots - 1);
        }
        if (picker->count * 4 >= picker->slots * 3)
            return false;
    }

    size_t head = (picker->slots + picker->count + 1) * sizeof(*candidates);
    if (head + label.size + 1 > picker->tail)
        return false;
    picker->tail -= label.size + 1;
    char *text = (char *)candidates + picker->tail;
    rb->memcpy(text, label.text, label.size);
    text[label.size] = '\0';
    picker->items[picker->count++] = picker->tail;
    if (picker->slots)
        candidates[slot] = picker->tail;
    return true;
}

static int compare_picker_labels(const void *left, const void *right)
{
    return compare_labels(raw_label(picker_label(*(const uint16_t *)left)),
                          raw_label(picker_label(*(const uint16_t *)right)));
}

static void edit_tag(int tag, char *value)
{
    /* The list owns the existing candidate buffer until it closes. */
    char text[TAGCACHE_BUFSZ];
    struct tag_picker picker = {.tail = MIN(capacity * sizeof(*candidates), UINT16_MAX)};
    if (tag == tag_composer && picker.tail >= 16)
    {
        picker.slots = 1;
        while (picker.slots < 4096 && (picker.slots * 2) * 8 <= picker.tail)
            picker.slots *= 2;
        rb->memset(candidates, 0, picker.slots * sizeof(*candidates));
    }
    picker.items = candidates + picker.slots;

    bool full = false;
    int action = ACTION_NONE;
    long next_event = *rb->current_tick + HZ / 4;
    if (rb->tagcache_search(&search, tag))
    {
        while (!full && rb->tagcache_get_next(&search, text, sizeof(text)))
        {
            if (TIME_AFTER(*rb->current_tick, next_event))
            {
                next_event = *rb->current_tick + HZ / 4;
                rb->yield();
                action = rb->get_action(CONTEXT_LIST, TIMEOUT_NOBLOCK);
                if (action == ACTION_STD_MENU || action == ACTION_STD_CANCEL || action == SYS_USB_CONNECTED)
                    break;
            }
            if (tag == tag_composer)
            {
                const char *cursor = text;
                struct label_span label;
                while (next_composer_label(&cursor, &label))
                    if (!add_picker_label(&picker, label))
                    {
                        full = true;
                        break;
                    }
            }
            else if (!missing_label(raw_label(text)))
                full = !add_picker_label(&picker, raw_label(text));
        }
    }
    rb->tagcache_search_finish(&search);
    if (action == SYS_USB_CONNECTED)
        handle_usb(action);
    if (usb || action == ACTION_STD_MENU || action == ACTION_STD_CANCEL)
        return;

    if (tag == tag_composer)
        rb->qsort(picker.items, picker.count, sizeof(*picker.items), compare_picker_labels);
    int focus = value[0] ? 1 : 0;
    for (unsigned i = 0; value[0] && i < picker.count; ++i)
    {
        const char *entry = picker_label(picker.items[i]);
        bool matches = tag == tag_composer ? !compare_labels(raw_label(entry),
            trimmed_label(value, rb->strlen(value))) : !rb->strcasecmp(entry, value);
        if (matches)
        {
            focus = i + 2;
            break;
        }
    }
    if (full)
        rb->splash(HZ, "List is full. Use Type a tag for other values.");

    struct simplelist_info info;
    rb->simplelist_info_init(&info, tag == tag_genre ? "Genre" : "Composer", picker.count + 2, &picker);
    info.selection = focus;
    info.get_name = tag_choice;
    info.action_callback = modal_list_event;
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
    {
        rb->strlcpy(text, value, sizeof(text));
        if (rb->kbd_input(text, sizeof(text), NULL) != 0)
            return;
        struct label_span label = trimmed_label(text, rb->strlen(text));
        if (tag == tag_composer && rb->strchr((const char *)label.text, ';'))
        {
            rb->splash(HZ, "Enter one Composer label here.");
            return;
        }
        rb->memcpy(value, label.text, label.size);
        value[label.size] = '\0';
    }
    else
        rb->strlcpy(value, tag_choice(info.selection, &picker, NULL, 0), TAGCACHE_BUFSZ);
}
/* Shared picker: end */

/* Shared preview: begin */
#define PREVIEW_SAMPLES 5

struct station_preview {
    unsigned int count;
    unsigned int samples;
    char titles[PREVIEW_SAMPLES][96];
};

static void preview_add(struct station_preview *preview, const char *name)
{
    ++preview->count;
    if (preview->samples < PREVIEW_SAMPLES)
    {
        char *title = preview->titles[preview->samples++];
        append_name(title, raw_label(name), sizeof(preview->titles[0]) - 1);
    }
}

static const char *preview_row(int row, void *data, char *buffer, size_t size)
{
    const struct station_preview *preview = data;
    if (row > 0)
        return preview->titles[row - 1];
    rb->snprintf(buffer, size, "%u %s", preview->count,
                 preview->count == 1 ? "matching track" : "matching tracks");
    return buffer;
}

static bool preview_playlist(struct station_preview *preview)
{
    if (!scan_playlist(&draft, edit_band))
        return false;
    for (unsigned int i = playlist_floor; i < capacity && preview->samples < PREVIEW_SAMPLES; ++i)
    {
        if (library[i].bands != TRACK_AVAILABLE ||
            !catalog_read(playlist_scan.fd, library[i].offset, path, sizeof(path)))
            continue;
        const char *slash = rb->strrchr(path, '/');
        const char *name = slash ? slash + 1 : path;
        int fd = rb->open(path, O_RDONLY);
        if (fd >= 0)
        {
            if (rb->get_metadata(&probe, fd, path) && probe.title && *probe.title)
                name = probe.title;
            rb->close(fd);
        }
        preview_add(preview, name);
    }
    preview->count = playlist_scan.staged;
    rb->close(playlist_scan.fd);
    playlist_scan.fd = -1;
    finish_playlist_scan(edit_band, false);
    return true;
}

static bool preview_database(struct station_preview *preview)
{
    if (!valid_years(&draft))
    {
        notice("From year must be before or equal to To year");
        return false;
    }
    if (!rb->tagcache_search(&search, tag_filename))
    {
        rb->tagcache_search_finish(&search);
        notice("Initialize or update Rockbox's Database");
        return false;
    }

    char filename[TAGCACHE_BUFSZ], tag[TAGCACHE_BUFSZ];
    long poll = *rb->current_tick;
    int action = ACTION_NONE;
    rb->splash(0, "Checking station…");
    while (rb->tagcache_get_next(&search, filename, sizeof(filename)))
    {
        action = station_scan_action(&poll);
        if (action)
            break;
        bool matches = catalog_filename(filename, rb->strlen(filename) + 1) &&
                       station_matches(&draft, rb->tagcache_get_numeric(&search, tag_year), tag);
        if (!matches)
            continue;
        if (preview->samples == PREVIEW_SAMPLES)
            ++preview->count;
        else if (rb->tagcache_retrieve(&search, search.idx_id, tag_title, tag, sizeof(tag)) &&
            !missing_label(raw_label(tag)))
            preview_add(preview, tag);
        else
        {
            const char *basename = rb->strrchr(filename, '/');
            preview_add(preview, basename ? basename + 1 : filename);
        }
    }
    rb->tagcache_search_finish(&search);
    if (action == SYS_USB_CONNECTED)
        handle_usb(action);
    return !action;
}

static void preview_station(void)
{
    struct station_preview preview = {0};
    bool ok = draft.playlist[0] ? preview_playlist(&preview) : preview_database(&preview);
    if (!ok)
        return;

    struct simplelist_info info;
    rb->simplelist_info_init(&info, "Station preview", preview.samples + 1, &preview);
    info.get_name = preview_row;
    info.action_callback = modal_list_event;
    info.hide_theme = true;
    if (rb->simplelist_show_list(&info))
    {
        usb = true;
        flush_radio(NULL);
    }
}
/* Shared preview: end */

/* Shared playlist_editor: begin */
static const char *playlist_option(int row, void *unused, char *buffer, size_t size)
{
    (void)unused;
    (void)buffer;
    (void)size;
    static const char *const options[] = {"Music database", "Choose playlist file…", "My own playlist"};
    return options[row];
}

static void edit_source(void)
{
    struct simplelist_info info;
    rb->simplelist_info_init(&info, "Station source", 3, NULL);
    info.selection = !draft.playlist[0] ? 0 : draft.playlist[0] == '@' ? 2 : 1;
    info.get_name = playlist_option;
    info.action_callback = modal_list_event;
    info.hide_theme = true;
    if (rb->simplelist_show_list(&info))
    {
        usb = true;
        flush_radio(NULL);
    }
    if (usb || info.selection < 0)
        return;
    if (info.selection == 0)
        draft.playlist[0] = '\0';
    else if (info.selection == 2)
        rb->strlcpy(draft.playlist, "@", sizeof(draft.playlist));
    else
    {
        char selection[MAX_PATH];
        struct browse_context browse = {
            .dirfilter = SHOW_PLAYLIST,
            .flags = BROWSE_SELECTONLY | BROWSE_NO_CONTEXT_MENU | BROWSE_DIRFILTER,
            .title = "Choose playlist",
            .icon = Icon_Playlist,
            .root = "/",
            .buf = selection,
            .bufsize = sizeof(selection),
        };
        rb->rockbox_browse(&browse);
        if (!(browse.flags & BROWSE_SELECTED))
            return;
        const char *extension = rb->strrchr(selection, '.');
        if (selection[0] != '/' || !extension ||
            (rb->strcasecmp(extension, ".m3u8") && rb->strcasecmp(extension, ".m3u")))
        {
            notice("Choose an M3U or M3U8 playlist");
            return;
        }
        rb->strlcpy(draft.playlist, selection, sizeof(draft.playlist));
    }
    open_menu(EDIT, STATION_SOURCE);
}

static bool has_playlist_target(void)
{
    for (int band = FIRST_CUSTOM; band < BAND_COUNT; ++band)
        if (stations[band].playlist[0] == '@')
            return true;
    return false;
}

static const char *playlist_target(int row, void *data, char *buffer, size_t size)
{
    (void)buffer;
    (void)size;
    return stations[((const int *)data)[row]].name;
}

static void append_station_track(int band)
{
    char filename[sizeof(RADIO_DIR) + 32], line[MAX_PATH + 2];
    playlist_filename(filename, sizeof(filename), band, false);
    int fd = rb->open(filename, O_CREAT | O_RDWR, 0666);
    if (fd < 0)
    {
        notice("Could not open station playlist");
        return;
    }
    int received;
    while ((received = rb->read_line(fd, line, sizeof(line))) > 0)
        if (!rb->strcmp(line, now_path))
        {
            rb->close(fd);
            notice("Song is already in this station");
            return;
        }
    off_t end = received < 0 ? -1 : rb->lseek(fd, 0, SEEK_END);
    bool ok = end >= 0;
    bool needs_newline = false;
    if (end > 0)
    {
        char last;
        ok = rb->lseek(fd, -1, SEEK_END) == end - 1 && rb->read(fd, &last, 1) == 1;
        needs_newline = ok && last != '\n';
    }
    if (ok)
    {
        line[0] = '\n';
        int length = rb->snprintf(line + 1, sizeof(line) - 1, "%s\n", now_path);
        const char *out = needs_newline ? line : line + 1;
        length += needs_newline;
        ok = rb->write(fd, out, length) == length;
        if (!ok)
            rb->ftruncate(fd, end);
    }
    if (rb->close(fd) < 0)
        ok = false;
    if (ok)
        stale_bands |= 1u << band;
    notice(ok ? "Song saved to station" : "Could not save song to station");
}

static void save_song_to_station(void)
{
    if (active < 0 || !catalog_filename(now_path, rb->strlen(now_path) + 1))
    {
        notice("Play a radio track first");
        return;
    }
    int bands[CUSTOM_STATIONS], count = 0;
    for (int band = FIRST_CUSTOM; band < BAND_COUNT; ++band)
        if (stations[band].playlist[0] == '@')
            bands[count++] = band;
    if (!count)
    {
        notice("Create a station with My own playlist");
        return;
    }
    struct simplelist_info info;
    rb->simplelist_info_init(&info, "Save song to station", count, bands);
    info.get_name = playlist_target;
    info.action_callback = modal_list_event;
    info.hide_theme = true;
    if (rb->simplelist_show_list(&info))
    {
        usb = true;
        flush_radio(NULL);
    }
    if (!usb && info.selection >= 0)
        append_station_track(bands[info.selection]);
}
/* Shared playlist_editor: end */

static void finish_station_edit(bool deleting)
{
    bool automatic_name = false;
    if (!deleting)
    {
        if (!draft.playlist[0] && !valid_years(&draft))
        {
            notice("From year must be before or equal to To year");
            return;
        }
        if (draft.playlist[0])
        {
            draft.from = draft.to = 0;
            draft.genre[0] = draft.composer[0] = '\0';
        }
        if (!stations[edit_band].name[0] && !has_filters(&draft))
        {
            notice("Choose a filter or playlist source");
            return;
        }
        automatic_name = !draft.name[0];
        if (automatic_name)
            suggest_name(draft.name);
    }
    struct station *station = &stations[edit_band];
    const struct station empty = {0};
    const struct station *replacement = deleting ? &empty : &draft;
    bool was_managed = station->playlist[0] == '@';
    bool will_be_managed = replacement->playlist[0] == '@';
    char managed_path[sizeof(RADIO_DIR) + 32];
    if (was_managed != will_be_managed)
        playlist_filename(managed_path, sizeof(managed_path), edit_band, false);
    if ((will_be_managed && !was_managed && rb->file_exists(managed_path) &&
         rb->remove(managed_path) < 0) || !save_stations(edit_band, replacement))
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
    if (was_managed && !will_be_managed)
        rb->remove(managed_path);
    if (deleting)
    {
        release_playlist_index(edit_band);
        compact_playlist_floor();
    }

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

/* Shared year_editor: begin */
static void edit_year_keyboard(int item)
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
/* Shared year_editor: end */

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
        if (settings[STANDARD_UI])
        {
            edit_year_keyboard(item);
            break;
        }
        year_value = item == FROM_YEAR ? draft.from : draft.to;
        year_place = 0;
        screen = EDIT_YEAR;
        break;
    case GENRE: edit_tag(tag_genre, draft.genre); break;
    case COMPOSER: edit_tag(tag_composer, draft.composer); break;
    case VISIBLE: draft.visible = !draft.visible; break;
    case PREVIEW_STATION: preview_station(); break;
    case STATION_SOURCE: edit_source(); break;
    case EDIT_JINGLE: edit_jingle(); break;
    case SAVE_STATION: finish_station_edit(false); break;
    case RESET_DELETE:
        if (edit_band < FIRST_CUSTOM)
        {
            default_station(edit_band, &draft);
            notice("Select Save station to restore this preset");
        }
        else if (settings[STANDARD_UI])
        {
            const char *const choices[] = {"Cancel", "Delete station"};
            if (show_text_list("Delete station?", choices, ARRAYLEN(choices), 0) == 1)
                finish_station_edit(true);
        }
        else
            screen = CONFIRM_DELETE;
        break;
    }
}

static void change_setting(int delta)
{
    int index = menu_items[selected];
    if (index == DELAY_MIN || index == DELAY_MAX)
    {
        int value = settings[index];
        if (settings[STANDARD_UI])
        {
            if (rb->set_int(setting_label[index], "s", UNIT_SEC, &value, NULL, 1, 0, MAX_DELAY, NULL))
            {
                usb = true;
                flush_radio(NULL);
                return;
            }
        }
        else
            value = MIN(MAX(value + delta, 0), MAX_DELAY);
        settings[index] = value;
        if (settings[DELAY_MIN] > settings[DELAY_MAX])
            settings[index == DELAY_MIN ? DELAY_MAX : DELAY_MIN] = settings[index];
    }
    else
    {
        settings[index] ^= 1;
        if (index == LIVE_DIAL && !settings[index])
            stop_live_dial();
    }
    dirty = true;
}

static void play_pause(void)
{
    if (active < 0)
        begin_tune(preferred_station(), false);
    else if (rb->audio_status() & AUDIO_STATUS_PAUSE)
        rb->audio_resume();
    else
        rb->audio_pause();
}

static void skip_track(void)
{
    if (active < 0 || play_after_id())
        return;
    if (position + 1 < queues[active].length)
        start_at(position + 1, 0);
    else
        advance_batch();
}

static void show_now_playing(void)
{
    if (!now_path[0])
    {
        notice("No radio track is playing");
        return;
    }
    char track_year[24], time[40];
    unsigned long seconds = elapsed / 1000, total = duration / 1000;
    rb->snprintf(time, sizeof(time), "%lu:%02lu / %lu:%02lu", seconds / 60,
                 seconds % 60, total / 60, total % 60);
    rb->snprintf(track_year, sizeof(track_year), "Year: %d", year);
    const char *const rows[] = {title, artist, album, time, track_year};
    show_text_list("Now playing", rows, ARRAYLEN(rows) - (year <= 0), 0);
}

static bool list_player_action(int item)
{
    switch (item)
    {
    case CHOOSE_STATION:
        open_menu(STATIONS, active >= 0 ? active : preferred_station());
        if (!menu_count)
            notice("Show a station in Manage Stations");
        break;
    case PLAY_PAUSE: play_pause(); break;
    case NOW_PLAYING: show_now_playing(); break;
    case SKIP_TRACK: skip_track(); break;
    case RESTART_TRACK: restart_track(); break;
    case MANAGE_STATIONS: open_menu(MANAGE, ADD_STATION); break;
    case OPEN_SETTINGS: open_menu(SETTINGS, 0); break;
    case SAVE_TO_STATION: save_song_to_station(); break;
    case EXIT_RADIO: return false;
    }
    return true;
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
            play_pause();
            break;
        case BUTTON_LEFT:
            restart_track();
            break;
        case BUTTON_RIGHT:
            skip_track();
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

    if (key == BUTTON_SCROLL_FWD && menu_count)
        selected = (selected + 1) % menu_count;
    else if (key == BUTTON_SCROLL_BACK && menu_count)
        selected = (selected + menu_count - 1) % menu_count;
    else if (button == BUTTON_MENU)
    {
        message = NULL;
        if (screen == LIST_PLAYER)
            return false;
        else if (screen == SETTINGS)
        {
            if (!save_settings())
                notice("Could not save radio settings");
            if (settings[STANDARD_UI] || settings_start_standard)
                open_player();
            else
                open_menu(STATIONS, OPEN_SETTINGS);
        }
        else if (screen == ERAS)
            open_menu(STATIONS, ERA_GROUP);
        else if (screen == MANAGE)
            open_menu(settings[STANDARD_UI] ? LIST_PLAYER : STATIONS, MANAGE_STATIONS);
        else if (screen == NAME_OPTIONS)
            open_menu(EDIT, EDIT_NAME);
        else if (screen == EDIT)
            open_menu(MANAGE, stations[edit_band].name[0] ? edit_band : ADD_STATION);
        else
            open_player();
    }
    else if (screen == SETTINGS && (button == BUTTON_SELECT ||
             key == BUTTON_LEFT || key == BUTTON_RIGHT))
    {
        if (item == TUNER_THEME || item == PACKS)
        {
            if (button == BUTTON_SELECT)
            {
                if (item == PACKS)
                    open_packs();
                else
                    choose_theme();
            }
        }
        else
            change_setting(key == BUTTON_LEFT ? -1 : 1);
    }
    else if (button == BUTTON_SELECT && menu_count)
    {
        if (screen == LIST_PLAYER)
            return list_player_action(item);
        else if (screen == MANAGE)
            edit_station(item);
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
        else if (item == SAVE_TO_STATION)
            save_song_to_station();
        else if (item == EXIT_RADIO)
            return false;
    }
    return true;
}

static bool standard_input(int action)
{
    if (action == ACTION_STD_CANCEL || action == ACTION_STD_MENU)
        return input(BUTTON_MENU);
    if (action == ACTION_STD_OK)
    {
        standard_menu_dirty = true;
        return input(BUTTON_SELECT);
    }
    if (pending < 0 && rb->gui_synclist_do_button(&standard_menu, &action))
        selected = rb->gui_synclist_get_sel_pos(&standard_menu);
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
    playlist_floor = capacity;
    for (int band = 0; band < BAND_COUNT; ++band)
        queues[band].last = -1;
    random_state = (uint32_t)*rb->current_tick ^ 0xa8b4135fu;
    if (!random_state)
        random_state = 1;

    rb->mkdir(PLUGIN_APPS_DATA_DIR);
    rb->mkdir(RADIO_DIR);
    load_settings();
#ifdef HAVE_LCD_COLOR
    load_theme();
#endif
    load_stations();
    system_backdrop = rb->lcd_get_backdrop();
    if (!settings[STANDARD_UI])
        rb->lcd_set_backdrop(NULL);
    open_player();

    int station = preferred_station();
    if (settings[SURPRISE] && station >= 0)
        begin_tune(station, true);

    while (!usb)
    {
        poll_audio();
        bool native_list = settings[STANDARD_UI];
        use_standard_view(native_list);
        if (message && TIME_AFTER(*rb->current_tick, message_until))
            message = NULL;

        if (pending >= 0)
            tune();
        if (usb)
            break;
        if (pending < 0)
        {
            if (native_list)
            {
                if (standard_menu_dirty)
                    draw_standard_menu();
            }
            else if (screen == RADIO)
                draw_radio();
            else if (screen == EDIT_YEAR || screen == CONFIRM_DELETE)
                draw_editor_prompt();
            else
                draw_menu();
        }

        long button = native_list ? rb->get_action(CONTEXT_LIST, HZ / 12) : rb->button_get_w_tmo(HZ / 12);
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
        else if (!(native_list ? standard_input(button) : input(button)))
            break;
    }

    restore_repeat();
    if (catalog >= 0)
        discard_catalog();
    if (!usb)
        discard_playlist_indexes();
    if (!usb && !save_settings())
        rb->splash(HZ, "Could not save radio settings");
    use_standard_view(false);
    rb->lcd_set_backdrop(system_backdrop);
    return usb ? PLUGIN_USB_CONNECTED : PLUGIN_OK;
}
