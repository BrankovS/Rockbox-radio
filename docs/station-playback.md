# Playlist Stations and Live Dial

## Preview a station

In the station editor, choose **Preview station** to check the count and up to five sample titles. Metadata stations count matching entries in the Rockbox Database. Update the Database after adding, moving, or retagging music. Playlist stations count distinct audio paths that exist on the player. A preview has no effect on a saved station or the playback queue.

## Put a playlist on the dial

1. Open **Manage Stations → New station → Source → Choose playlist file…**.
2. Select an M3U or M3U8 playlist on the player. Give the station a name or keep the playlist’s name.
3. Save it and choose it from **Stations**.

Radio reads the selected file using Rockbox’s playlist reader, including relative paths. Its playback queue skips duplicate paths and missing files. Keep the source playlist at the selected location. Reopen Radio after editing it elsewhere. Playlist stations only need the playlist and the music files it references. Presets and metadata stations still use the Database.

To build a playlist on the player, choose **Source → My own playlist**. While listening to any Radio station, choose **Save song to station**, then select your playlist station. On iPod Video, press **Select** on the tuner to find the action. In Lite, look in the main menu. Tune to the station to hear the updated playlist. Saving a track adds its path to the edition’s own playlist file. Deleting that station clears its private list. Existing playlists selected from the file browser stay intact.

Playlist indexing shares the same limited memory as the Database index. If a very large playlist cannot load, try a smaller one. With artist separation enabled, Radio checks a limited number of playlist tracks to keep tuning responsive.

## Let stations stay on the air

Turn on **Settings → Live Dial**. After you visit a station, it advances while you’re tuned elsewhere, even if you paused before tuning away. Tune back to hear the point it has reached. The feature is off by default. The setting is remembered, and the station timelines start fresh after you close and reopen Radio. After 30 minutes away or 48 tracks of catch-up, Radio uses a fresh position to keep retuning responsive.
