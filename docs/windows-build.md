# Windows build notes

These release builds used MSYS2, GNU Make, and Arm GNU Toolchain 13.3.rel1. The [Windows build patch](windows-build.patch) adjusts the compiler prefix and MSYS2 path handling in Rockbox `v4.0-final`.

From the Rockbox source folder, apply the Windows patch and the edition patch you want to build.

| Edition | Plugin patch | Make target suffix |
| --- | --- | --- |
| iPod Video | [rockbox-radio.patch](../ipod-video/rockbox-radio.patch) | `apps/plugins/rockbox_radio.rock` |
| Radio Lite | [rockbox-radio-lite.patch](../radio-lite/rockbox-radio-lite.patch) | `apps/plugins/rockbox_radio_lite.rock` |

Put the toolchain and MSYS2 tools on PATH. Replace `YOUR_ROCKBOX_TARGET` with the target for your player.

```sh
git apply /path/to/rockbox-radio-lite.patch
git apply /path/to/windows-build.patch
mkdir build-lite
cd build-lite
target=YOUR_ROCKBOX_TARGET
../tools/configure --target="$target" --type=n --no-ccache
make -j4 "$PWD/sysfont.h" "$PWD/lang_enum.h" "$PWD/apps/core_asmdefs.h"
make -j4 "$PWD/apps/plugins/rockbox_radio_lite.rock"
```

Use the target for your device. To build the original edition, apply its patch and use `--target=ipodvideo` and the `rockbox_radio.rock` make target.
