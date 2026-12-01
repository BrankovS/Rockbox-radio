# v1.5.0 verification

| Edition | Native build | Runtime verification |
| --- | --- | --- |
| Rockbox Radio | iPod Video ARM build targeting Rockbox 4.0, model ID 15 and plugin API 273 | iPod Video simulator with the original clickwheel UI |
| Rockbox Radio Lite | Separate Sansa Clip+ ARM compile check, model ID 66 and plugin API 273 | Separate plugin in the iPod Video simulator using Rockbox menus and the optional tuner |

Both patches were checked against Rockbox `v4.0-final` at `e094c599fa60236527f9e272e0b8309d7696e399`. They apply in either order and yield the exact shipped C files. The Lite release contains source. The Sansa compile check verifies a different display and control target, with physical testing of both editions still pending.

## Themes and interface checks

- Selected all five presets in each color simulator and checked the displayed background colors. Used the Rockbox RGB picker to change both the accent and background tint. Confirmed that Cancel discarded an edit and custom colors survived switching presets and restarting.
- Switched both editions between retro and standard interfaces, relaunched, and confirmed the selected view loaded. Tuned a station and verified decoded audio. Switching back left the active queue intact.
- Tested pause and resume, Now Playing details, and Composer station creation in the iPod edition’s standard interface.
- Tested preset and custom palette contrast on RGB888 and RGB565. The separate Sansa Clip+ build keeps the interface menu and compiles without the RGB picker.

The compiled plugin code produced no C diagnostics. The native Rockbox linker emitted its existing read/write/execute load-segment warning for both ARM targets.

## Reproduce the host checks

Run `python3 tests/test-stations.py` with GCC on PATH. It compiles the embedded station code from each shipped C file and exercises all filter combinations, Unicode folding, malformed or missing tags, label deduplication, and a picker stress case. Python 3.13 supplies Unicode 15.1, the reference for the exhaustive case-folding check. Other Unicode versions run the fixed case-folding fixtures. `python3 tools/sync-station-code.py --check` checks that the common code is present identically in both standalone files. Build or run either edition without the development scripts.

Run `python3 tests/test-live-dial.py` to test exact track boundaries, repeat tuning, a batch refill, missing duration, clock rollover, and turning Live Dial off.

Run `python3 tests/test-themes.py` to check the actual palette code and rendered color contrast under the two display encodings.

Run `python3 tools/package-release.py v1.5.0 <output-directory>` to verify the build manifest, patch payloads, and binary header, and create the two packages.

[v1.4.0 verification](https://github.com/BrankovS/Rockbox-radio/blob/v1.4.0/docs/verification.md)
