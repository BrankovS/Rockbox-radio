# v1.4.0 verification

| Edition | Native build | Runtime verification |
| --- | --- | --- |
| Rockbox Radio | iPod Video ARM build targeting Rockbox 4.0, model ID 15 and plugin API 273 | iPod Video simulator with the original clickwheel UI |
| Rockbox Radio Lite | Separate Sansa Clip+ ARM compile check, model ID 66 and plugin API 273 | Separate plugin in the iPod Video simulator using Rockbox menus and the optional tuner |

Both patches were checked against Rockbox `v4.0-final` at `e094c599fa60236527f9e272e0b8309d7696e399`. They apply in either order and yield the exact shipped C files. The Lite release contains source. The Sansa compile check verifies a different display and control target, with physical testing of both editions still pending.

## Simulator checks

- Previewed a Composer draft with five matching titles. Verified that preview opened before saving, left the draft intact, and created no playback queue.
- Browsed to an M3U8 with a UTF-8 BOM, CRLF line endings, relative and absolute paths, a duplicate, and a missing track. Both editions previewed and played the two available tracks without a Database. Created a private playlist station, saved a playing track, checked duplicate protection, and tuned the resulting one-track station. The original source playlists were unchanged.
- Tuned away from a Live Dial station playing one tone, waited past the track boundary, and tuned back. The tuner showed an elapsed position in the next track and the decoded PCM contained that track’s distinct frequency. Repeated separately for iPod Video and Lite.
- Enabled and disabled Live Dial from Settings in both editions. The older settings file was preserved byte for byte with Live Dial off.
- Indexed a 3,000-entry playlist and a 12,012-track Database in the same session in each edition. Both station types refilled to a second 24-track batch without repeats.
- Retested all seven Year, Genre, and Composer filter combinations, invalid ranges, edit and visibility controls, station recall, a legacy whole-field Composer station, and the settings upgrade. Separate playback runs verified Surprise Start seek, skip and refill, restart while playing or paused, and continued playback after exit.
- The simulator uses test audio and a host filesystem. Physical-device operation and tuning speed on older disks are still unverified.

The compiled plugin code produced no C diagnostics. The native Rockbox linker emitted its existing read/write/execute load-segment warning for both ARM targets.

## Reproduce the host checks

Run `python3 tests/test-stations.py` with GCC on PATH. It compiles the embedded station code from each shipped C file and exercises all filter combinations, Unicode folding, malformed or missing tags, label deduplication, and a picker stress case. Python 3.13 supplies Unicode 15.1, the reference for the exhaustive case-folding check. Other Unicode versions run the fixed case-folding fixtures. `python3 tools/sync-station-code.py --check` checks that the common code is present identically in both standalone files. Build or run either edition without the development scripts.

Run `python3 tests/test-live-dial.py` to test exact track boundaries, repeat tuning, a batch refill, missing duration, clock rollover, and turning Live Dial off.

Run `python3 tools/package-release.py v1.4.0 <output-directory>` to verify the build manifest, patch payloads, and binary header, and create the two release assets.

[v1.3.0 verification](https://github.com/BrankovS/Rockbox-radio/blob/v1.3.0/docs/verification.md)
