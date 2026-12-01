# Changelog

## v1.6.0

### Rockbox Radio — iPod Video

- Import and export station and theme packs from either interface. Both views show when a station ID is playing.

### Rockbox Radio Lite

- Import and export station packs on supported displays. Color builds can also import and export tuner themes. Station IDs work with the standard list and optional retro tuner.

### Both editions

- **Settings → Packs** shares custom station names, filters, and visibility. Import adds to free slots. Playlist stations can be linked to a local playlist after import.
- Assign a local jingle up to 15 seconds long through a station’s **Station ID** setting. It plays on tune-in, can be skipped, and is omitted from automatic queue refills.
- Existing configurations still load. Theme packs preserve both the chosen preset and custom colors.

## v1.5.0

### Rockbox Radio — iPod Video

- **Settings → Tuner theme** recolors the custom tuner, tuning screen, and clickwheel menus.
- **Settings → Interface** switches between the original tuner and a native Rockbox list with station selection, playback controls, Now Playing details, and station management.

### Rockbox Radio Lite

- Color players can use the same themes in the optional retro tuner. Standard Rockbox lists use the player’s theme, and monochrome players use their usual tuner display.
- **Settings → Interface** switches between the standard list and the retro tuner and remembers which view to open at launch.

### Both editions

- Choose Classic Green, Amber Dash, Ice Blue, Neon Plum, or High Contrast. Classic Green is the original look and the default.
- Pick a custom accent and background tint with Rockbox’s RGB controls. Radio adjusts extreme choices for readability.
- Theme settings persist independently for each edition and leave existing station and playback settings intact.

## v1.4.0

### Rockbox Radio — iPod Video

- Preview a station from the clickwheel editor and save the currently playing track to your own playlist station from the station list.
- Enable Live Dial in the tuner’s Settings. The ready-to-install Rockbox 4.0 plugin targets iPod Video 5G and 5.5G.

### Rockbox Radio Lite

- Preview and create playlist stations with standard Rockbox menus. **Save song to station** is in the main menu.
- Live Dial also works with the optional retro tuner. The release includes the portable C source, build patch, and installation instructions.

### Both editions

- Preview a station’s match count and up to five sample titles before saving.
- Tune into existing M3U and M3U8 playlists, or make a private playlist station and add tracks from inside Radio.
- Live Dial advances visited stations while you are tuned elsewhere. It is off by default and starts a fresh timeline each time you open Radio.
- Existing metadata stations and settings load from v1.3.0 and earlier. Each edition keeps its own data and eight custom station slots.

## v1.3.0

### Rockbox Radio — iPod Video

- The clickwheel station editor opens directly from **New station** and supports Composer-only stations and every Year, Genre, and Composer combination.
- Renamed the visibility control to **Show in list**. The ready-to-install Rockbox 4.0 plugin has been rebuilt for iPod Video 5G and 5.5G.

### Rockbox Radio Lite

- The standard Rockbox menus use the same filter combinations, naming, and station management. The plain menu remains the default and the retro tuner is optional.
- The release includes the standalone C source and matching build patch for ports.

### Both editions

- One song can belong to multiple Composer stations through semicolon-separated labels. Complete labels match without regard to case or surrounding whitespace.
- Pick individual Composer labels from a deduplicated list or enter one manually. Suggested names account for the selected filters.
- Year and Genre checks run before Composer lookups where possible. The Composer picker reuses the queue's scratch buffer with a bounded index.
- Restarting a track starts it from the beginning immediately and preserves the paused state.
- Saved stations and settings from 1.2.0 retain their format, including older filters that stored the entire Composer field.

## 1.2.0

### Rockbox Radio for iPod Video

- Added **Manage Stations**. Create up to eight custom stations, rename or hide presets, restore preset defaults, and delete custom stations.
- Choose **Years**, **Genre**, or **Years + Genre**. Year ranges include both endpoints. For example, a Pop station from 1990 through 2007 suggests `Pop 1990-2007 FM`. Keep the suggestion or enter your own name.
- Genre and Composer filters read the Rockbox Database. Station definitions and visibility are saved across restarts.



### Rockbox Radio Lite

- Added a portable source edition with standard Rockbox menus and controls. Build it for your player's Rockbox target using the included source and patch.
- The plain list is the default. Choose **Retro tuner** from the main menu for the optional visual display, or enable **Settings → Open retro tuner** to show it automatically.
- Lite can be installed alongside the iPod Video edition and keeps its own station settings.

## v0.1.0

Initial preview for the Apple iPod Video 5G and 5.5G running Rockbox 4.0.

- Three offline stations and five custom decade presets using Rockbox's music database.
- Station-specific shuffle, Surprise Start, playback controls, and persistent settings.
- Verified in the iPod Video simulator with tagged MP3s. Physical-device testing remains unverified.

**Release asset** `rockbox_radio.rock`  
**SHA-256** `57ec14bed865caf0fe55b6aa656df3fa6c456128ee9f1a5609c886e4e2128ffd`
