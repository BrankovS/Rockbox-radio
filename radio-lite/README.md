# Rockbox Radio Lite

Radio Lite plays offline stations from your Rockbox music database or playlists. It starts with Rockbox's standard lists, keyboard, and playback actions. You can also open a retro tuner that adapts to the player's screen.

![Radio Lite’s optional retro tuner in the iPod Video simulator](tuner.png)

## Build and install

The Lite package contains one C source file and a build patch. Build `rockbox_radio_lite.rock` for the Rockbox target and firmware on your player, then copy it to `/.rockbox/rocks/apps/`. Rockbox checks the target ID and plugin API when it loads a `.rock` file.

Initialize the Rockbox Database if you use presets or metadata stations, then open **Plugins → Applications → rockbox_radio_lite**. The first launch uses Surprise Start by default. Use your player's normal Back action to cancel tuning.

Radio Lite can be installed alongside Rockbox Radio. Its stations, settings, and working playlists live in `/.rockbox/rocks/apps/rockbox-radio-lite/`.

## Use it

- **Stations** tunes to a preset or a saved station. Choose **Retro tuner** from the main menu to see the animated display on roomier color screens or the compact layout on smaller and monochrome screens. Use your normal Select or Menu action to return to the controls.
- **Manage Stations → New station** opens one editor. Choose a playlist under **Source** or set at least one Year, Genre, or Composer filter. Year bounds are inclusive. A blank side or `0000` leaves that side open. Choose **Preview station** to see the match count and sample titles before saving.
- Pick a **Genre** or **Composer** value from the Database, use **Type a tag…** to enter one, or choose **Any** to clear it. A song must match every filter you set. Composer looks for one complete label in a semicolon-separated value. [Composer tagging guide](../docs/composer-stations.md)
- Save to use the suggested name or open **Name** to type one. Edit a saved station to change filters, rename it, set **Show in list** to **No**, or delete it. Presets can be restored.
- **Save song to station** appears in the main menu when you have a station created with **My own playlist**. Use it while a radio track is playing to add that track. [Playlist Stations and Live Dial guide](../docs/station-playback.md)
- **Settings** includes Surprise Start, station recall, full-cycle shuffle, artist separation, and **Live Dial** to advance visited stations while you listen elsewhere. Choose **Interface** to switch between the standard list and the retro tuner and remember which to open next time. Use Select or Menu in the tuner to return to the controls.
- On color players, **Settings → Tuner theme** sets the optional retro tuner’s colors. Choose a preset or use **Custom colors…** to pick an accent and background tint with your player’s RGB controls. Select **Apply custom colors** to save. Standard menus use your Rockbox theme. Monochrome players keep their regular tuner display.
- Use **Settings → Packs** to share custom stations. Color players can also share tuner themes. To add a local jingle, edit a station and open **Station ID**. Use **Next track** to skip it or turn jingles off under **Settings → Station IDs**. [Packs and station IDs guide](../docs/packs-and-station-ids.md)

Radio Lite plays files already on the player. Update the Rockbox Database after retagging files. Tuning replaces the current playback queue. The loaded batch can keep playing after exit, and future batches are queued while the plugin runs.

## Build for another player

Use the Rockbox source and toolchain that match the firmware on the player. The included patch was prepared for Rockbox `v4.0-final` at `e094c599fa60236527f9e272e0b8309d7696e399` and registers the plugin for targets that enable the music database (`HAVE_TAGCACHE`).

```sh
git clone --branch v4.0-final https://github.com/Rockbox/rockbox.git
cd rockbox
git apply /path/to/rockbox-radio-lite.patch
mkdir build-lite
cd build-lite
target=YOUR_ROCKBOX_TARGET
../tools/configure --target="$target" --type=n --no-ccache
make -j4 "$PWD/sysfont.h" "$PWD/lang_enum.h" "$PWD/apps/core_asmdefs.h"
make -j4 "$PWD/apps/plugins/rockbox_radio_lite.rock"
```

Replace `YOUR_ROCKBOX_TARGET` with your player’s Rockbox target. If its build uses different generated headers, run the standard `make -j4` build instead. The single C file is included for adapting a port. MSYS2 users with an `arm-none-eabi` toolchain can apply the [Windows build patch](../docs/windows-build.patch) before configuring.

## Verification

The Lite and original source patches apply together in either order. See the [verification notes](../docs/verification.md) for the Lite build and simulator checks. Physical-device testing is pending.

## License

Rockbox Radio Lite is distributed under GPL-2.0-or-later. See [LICENSE](../LICENSE).
