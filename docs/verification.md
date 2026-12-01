# v1.3.0 verification

| Edition | Native build | Runtime verification |
| --- | --- | --- |
| Rockbox Radio | iPod Video ARM build targeting Rockbox 4.0, model ID 15 and plugin API 273 | iPod Video simulator with the original clickwheel UI |
| Rockbox Radio Lite | Separate Sansa Clip+ ARM compile check, model ID 66 and plugin API 273 | Separate plugin in the iPod Video simulator using Rockbox menus and the optional tuner |

Both patches were checked against Rockbox `v4.0-final` at `e094c599fa60236527f9e272e0b8309d7696e399`. They apply in either order and yield the exact shipped C files. The Lite release contains source. The Sansa compile check verifies a different display and control target, with physical testing of both editions still pending.

## Simulator and automated checks

- Created and tuned all seven Year, Genre, and Composer filter combinations in each edition. Checked real playlists and decoded audio, inclusive years, multi-label and single-value Composer, the exact-match boundary, empty metadata, and accented case folding.
- Tested invalid year ranges, unfiltered new stations, unmatched manual labels, sorted individual Composer choices, hiding and renaming, deletion, and station recall after restart. Verified that v1.2 station and settings files carried forward, including a legacy whole-field Composer filter.
- Retagged an existing MP3, ran Rockbox’s **Update Now**, waited for the Database commit, and verified that reopening either edition used the new Composer label. The native MP3 and FLAC multi-value samples exposed only their first value to the Database.
- Indexed 12,012 paths and verified two distinct 24-track batches of eligible tracks in each edition. This measures simulator correctness at that library size. Slow-disk performance and the limit of about 33,600 indexed tracks on the iPod Video build still need physical testing.
- Exercised playback, pause and resume, skip and refill, Surprise Start with a random seek, restart while playing or paused, and leaving playback active after exit. Checked the iPod Video presets and artist separation with the earlier regression fixture.

The compiled plugin code produced no C diagnostics. The native Rockbox linker emitted its existing read/write/execute load-segment warning for both ARM targets.

## Reproduce the host checks

Run `python3 tests/test-stations.py` with GCC on PATH. It compiles the embedded station code from each shipped C file and exercises all filter combinations, Unicode folding, malformed or missing tags, label deduplication, and a picker stress case. Python 3.13 supplies Unicode 15.1, the reference for the exhaustive case-folding check. Other Unicode versions run the fixed case-folding fixtures. `python3 tools/sync-station-code.py --check` checks that the common code is present identically in both standalone files. Build or run either edition without the development scripts.

Run `python3 tools/package-release.py v1.3.0 <output-directory>` to verify the build manifest, patch payloads, and binary header, and create the two release assets.
