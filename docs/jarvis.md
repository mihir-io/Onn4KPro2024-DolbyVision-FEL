# Dolby Vision FEL on the 2024 onn 4K Pro

This experimental Magisk module enables hardware composition of the base and full enhancement
layers of Dolby Vision Profile 7 on the first-generation onn 4K Pro. The supported configuration
uses display-led (sink-led) Dolby Vision with a compatible TV.

| Requirement | Supported configuration |
|---|---|
| Device | 2024 onn 4K Pro, Amlogic S905X4 (SC2), board `jarvis`, Android device `SNA` |
| Firmware | Android TV 14, `URO4.260304.092` (`16202347`) |
| Kernel | `5.15.196-android14-11-gf2aa4cc3e893` |
| Root | Magisk, tested with 30.7 |
| Player | [VLC FEL 0.2.26 ARMv7](https://github.com/djnice/vlc-fel-android/releases/tag/v0.2.26-poc) |

The installer and startup service check the board, device, firmware, and kernel. Check the
firmware under **Settings → System → About → Android TV OS build**, or over ADB:

```sh
adb shell getprop ro.product.board
adb shell getprop ro.product.device
adb shell getprop ro.build.version.incremental
adb shell uname -r
```

## Install and verify

1. Download [onn-dvfel-jarvis-16202347-magisk.zip](https://github.com/mihir-io/Onn4KPro2024-DolbyVision-FEL/releases/download/v2026.12.13.2-jarvis/onn-dvfel-jarvis-16202347-magisk.zip)
   and put it on the device. To create it locally, follow [Building](#building).
2. In Magisk, open **Modules → Install from storage**, select the ZIP, and reboot when Magisk
   finishes. This is an install on a box that already has Magisk root. The service loads the
   kernel module in memory at boot.
3. Check for `/dev/dvfel` with `adb shell ls -l /dev/dvfel`. For module startup messages, use
   `adb logcat -d -s dvfel-jarvis`.
4. Use display-led Dolby Vision and play a Profile 7 FEL title in VLC FEL. In the
   [red FEL pattern](https://ex.zewkin.net/DV%20FEL%20Tests/), look for one stable
   **THIS DEVICE CAN DECODE FEL** message in the middle of the screen.

To remove the module, select it in **Magisk → Modules**, tap **Remove**, and reboot.

## Validation

Version `2026.12.13.2` passed 29 ioctl checks. After installing through Magisk and rebooting, VLC
FEL played the red pattern, a 28-second Blu-ray credits excerpt, and the rotating-gradient camera
clip over HTTP at 4K 60 Hz in display-led Dolby Vision. The TV showed a single stable pass message,
readable credits, and the faint woman holding a camera. The driver returned all 5,258 enhancement
buffers handed to the display across those runs.

The `jarvis` kernel path enables SC2 Core1A composition and keeps the base picture on VD1 and the
enhancement picture on VD2. The plane fix is needed even when the driver successfully pairs the
frames. The 2026 module’s settings app and LLDV-as-HDR10 mode are specific to that release.

## Building

Use Linux with Android Clang `r487747c` on `PATH`. Prepare the CoreELEC Amlogic Linux
`5.15.196_20260306` source tree and link Amlogic `common_drivers` `5.15.196_20260225` at
`common_drivers` inside it. Prepare a stock input directory from your `16202347` device with:

- The decompressed ARM64 kernel as `Image`.
- The decompressed `/proc/config.gz` as `kernel.config`.
- The stock kernel modules under `vendor-modules/`.
- `kernel-symbols.txt` from `llvm-nm -n` on the stock ELF reconstructed with `vmlinux-to-elf`.

The build checks the stock export versions against the stock modules before verifying the
compiled kernel module.

```sh
KERNEL_SRC=/path/to/linux STOCK_DIR=/path/to/stock bash kernel/tools/build_jarvis.sh
bash magisk/build_jarvis_module.sh
```

The outputs are `dist/dvfel-jarvis-16202347.ko` and
`dist/onn-dvfel-jarvis-16202347-magisk.zip`.

See the [project credits](../NOTICE.md#2024-onn-4k-pro-port) for the 2024 port’s origins.
