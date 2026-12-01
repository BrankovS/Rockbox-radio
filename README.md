# Rockbox Radio

Turn the music on your Rockbox player into offline shuffle stations. Tune into the whole library, pick an era, combine Year, Genre, and Composer filters, or put a saved playlist on the dial.

## Choose your edition

| Edition | What’s included | Where to find it |
| --- | --- | --- |
| **Rockbox Radio** | Ready-to-install Rockbox 4.0 plugin for iPod Video 5G and 5.5G | [iPod Video edition](ipod-video/) |
| **Rockbox Radio Lite** | One portable source file and build patch for Rockbox targets with the Database | [Lite source edition](radio-lite/) |

The iPod Video edition has the original clickwheel tuner. Lite starts with standard Rockbox menus and playback controls. Its optional retro tuner adapts to color and monochrome screens. Both editions can live on the same player and keep their own station settings.

![Radio Lite’s optional retro tuner in the iPod Video simulator](radio-lite/tuner.png)

## Install

1. For iPod Video 5G or 5.5G, download `rockbox_radio.rock` from [Releases](https://github.com/BrankovS/Rockbox-radio/releases). To use Lite, follow the [build instructions](radio-lite/README.md) for your Rockbox target and firmware.
2. Copy the `.rock` file to `/.rockbox/rocks/apps/`.
3. If you use presets or metadata stations, initialize the Rockbox Database. After adding or retagging music, update it.
4. Open **Plugins → Applications** and select `rockbox_radio` or `rockbox_radio_lite`.

Compiled plugins are specific to their Rockbox target and firmware. Each edition folder contains its source and a build patch.

## Make a station

Open **Manage Stations → New station**. Choose at least one filter, or open **Source** to choose an existing playlist or start your own. **Preview station** shows the track count and up to five sample titles before you save. Keep the suggested name or enter your own. Year bounds are inclusive, and a track must match every filter you set.

To put a song in several custom stations, use one Composer text value such as `Rainy Day Radio; Night Drive FM`, update the Rockbox Database, and choose one of those labels as the station’s **Composer** filter. Labels are matched in full, regardless of case or surrounding spaces. Radio reads the tags without writing to music files. Keep genuine composer credits if you use that field for credits. [Tagging guide](docs/composer-stations.md)

Use **Save song to station** to add the track you are hearing to a station created with **My own playlist**. Turn on **Settings → Live Dial** to let stations you’ve already visited advance while you listen elsewhere. [Playlist Stations and Live Dial guide](docs/station-playback.md)

On color screens, open **Settings → Tuner theme**. Choose Classic Green, Amber Dash, Ice Blue, Neon Plum, or High Contrast. Open **Custom colors…** to pick an accent and background tint. Lite applies the theme in its optional retro tuner.

Use **Settings → Interface** to switch between **Retro tuner** and **Standard list**. The iPod Video edition starts in the retro tuner. Lite starts in the standard list. Radio remembers your choice.

Use **Settings → Packs** to share custom stations and tuner colors between players. Give any station a short local jingle under **Manage Stations → Station ID**. [Packs and station IDs guide](docs/packs-and-station-ids.md)

See the [changelog](CHANGELOG.md) for what changed in v1.6.0.
