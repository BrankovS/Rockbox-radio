# Packs and station IDs

## Export and import packs

Open **Settings → Packs**. **Export station pack** writes all custom station definitions to a numbered `.rrpack` file in `/Radio Packs/`. It includes station names, visibility, and Year, Genre, and Composer filters. Built-in presets keep their own slots.

Copy the file to the other player. Open **Import station pack**, browse to it, and confirm the number of stations to add. Import adds to free slots and leaves existing stations in place. If there are too few slots, the whole import stops. Packs work between Rockbox Radio and Radio Lite.

Playlist stations keep their names and appear with **Choose local playlist** as the source after import. In **Manage Stations**, choose **Source** to link to a playlist on that player. Pack files contain the station definitions. Music, playlist contents, and jingle files stay on the original player.

On a color player, **Export theme pack** saves the active tuner scheme and the custom accent and background tint. **Import theme pack** applies it after confirmation. The standard list follows the Rockbox theme. A monochrome Lite build supports station packs and station IDs.

## Add a station jingle

1. Copy a supported audio file up to 15 seconds long to the player. A short MP3 works.
2. Open **Manage Stations**, select the station, then open **Station ID → Choose audio file…**.
3. Pick the file and save the station. Tune away and back to hear it.

The jingle plays on tune-in, before the next song. It stays out of the station’s repeat history and plays once per tune-in even when the queue refills. Use **Next** to skip it. Turn all jingles off under **Settings → Station IDs**, or remove a jingle in the station editor. If a local file disappears, the station tunes directly to music.

If you want the jingles kept out of Database-based music stations, keep them in a dedicated folder such as `/Jingles/`, put an empty file named `database.ignore` there, and update the Rockbox Database. [Rockbox Database source](https://github.com/Rockbox/rockbox/blob/v4.0-final/apps/tagcache.c)
