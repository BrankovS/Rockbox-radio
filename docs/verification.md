# v1.6.0 verification

| Edition | Native build | Runtime verification |
| --- | --- | --- |
| Rockbox Radio | iPod Video ARM build targeting Rockbox 4.0, model ID 15 and plugin API 273 | iPod Video simulator with the original clickwheel UI |
| Rockbox Radio Lite | Separate Sansa Clip+ ARM compile check, model ID 66 and plugin API 273 | Separate plugin in the iPod Video simulator using Rockbox menus and the optional tuner |

Both patches were checked against Rockbox `v4.0-final` at `e094c599fa60236527f9e272e0b8309d7696e399`. They apply in either order and yield the exact shipped C files. The Lite release contains source. The Sansa compile check verifies a different display and control target, with physical testing of both editions still pending.

## Packs and station IDs

- Exported paired metadata and playlist stations and a custom theme in each color simulator. Verified that the station pack kept visibility and filters and omitted playlist and jingle paths.
- Imported between the two editions in both directions. Checked confirmation and cancellation, rejected a truncated pack, preserved an existing station, and verified the custom theme and portable playlist placeholder after import.
- Used decoded audio to confirm a jingle played before music in both editions. Verified the transition after a natural finish and after pressing Next. Removing the source file still allowed the station to play music.
- Tested Surprise Start’s nonzero seek after a jingle, a refill without a second jingle, and the saved global Off setting in both simulators. The separate Sansa Clip+ ARM build includes station packs and jingles.

The compiled plugin code produced no C diagnostics. The native Rockbox linker emitted its existing read/write/execute load-segment warning for both ARM targets.

## Reproduce the host checks

Run `python3 tests/test-stations.py` with GCC on PATH. It compiles the embedded station code from each shipped C file and exercises all filter combinations, Unicode folding, malformed or missing tags, label deduplication, and a picker stress case. Python 3.13 supplies Unicode 15.1, the reference for the exhaustive case-folding check. Other Unicode versions run the fixed case-folding fixtures. `python3 tools/sync-station-code.py --check` checks that the common code is present identically in both standalone files. Build or run either edition without the development scripts.

Run `python3 tests/test-live-dial.py` to test exact track boundaries, repeat tuning, a batch refill, missing duration, clock rollover, and turning Live Dial off.

Run `python3 tests/test-themes.py` to check the actual palette code and rendered color contrast under the two display encodings.

Run `python3 tests/test-packs.py` to exercise portable station records, UTF-8 names, maximum field lengths, local-path omission, and rejection of truncated data and embedded NULs.

Run `python3 tools/package-release.py v1.6.0 <output-directory>` to verify the build manifest, patch payloads, and binary header, and create the two packages.

[v1.5.0 verification](https://github.com/BrankovS/Rockbox-radio/blob/v1.5.0/docs/verification.md)
