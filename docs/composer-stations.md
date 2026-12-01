# Composer stations

Use Composer labels to put a song in several mood or theme stations while keeping its Genre and Year tags. The feature is optional. If you use Composer to credit composers, keep those credits and use the other station filters as needed.

1. In a music tag editor, set **one Composer text value** to `Rainy Day Radio; Night Drive FM; Melancholy FM`.
2. Copy or sync the tagged files to the player. Update the Rockbox **Database**, let it finish, and reopen Radio.
3. Open **Manage Stations → New station → Composer** and pick `Rainy Day Radio`. You can also use **Type a tag…** and enter one label. Leave the other filters on **Any** for a Composer-only station.
4. Save the station and select it from **Stations**. Create a second station for `Night Drive FM` to hear the same song in both.

Radio splits the indexed Composer text at semicolons and matches each complete label without regard to case or surrounding whitespace. Repeated and empty labels are skipped. `Rainy Day Radio` only matches that label. A station with Year or Genre filters also requires those filters to match. Radio reads metadata from the Database and leaves the music files intact.

Enter all labels in a single text field. Rockbox 4.0 exposes one indexed Composer string per track. The simulator indexed the first value of native multi-value MP3 (ID3v2.4) and FLAC tags in the tested files. If your tag editor has a multi-value mode, check that it writes literal semicolons in one value. Rockbox may also limit the length of the indexed text. [Rockbox Database source](https://raw.githubusercontent.com/Rockbox/rockbox/v4.0-final/apps/tagcache.c) · [Rockbox metadata parser](https://raw.githubusercontent.com/Rockbox/rockbox/v4.0-final/lib/rbcodec/metadata/metadata_common.c)

Older saved filters with an entire semicolon-containing Composer field still match that whole field. Edit one of those stations and pick an individual label if you want to expand it to songs with that label in any position. If the picker reaches its memory limit, use **Type a tag…** for other labels.
