# Dolby Vision FEL for the 2024 onn 4K Pro

This Magisk module enables hardware composition of the base layer and full enhancement layer
(FEL) in Dolby Vision Profile 7 video on the 2024 onn 4K Pro.

## What you need

| Requirement | Supported configuration |
| --- | --- |
| Device | 2024 onn 4K Pro with Amlogic S905X4 (SC2), board `jarvis`, Android device `SNA` |
| Firmware | Android TV 14, `URO4.260304.092` (build `16202347`) |
| Kernel | `5.15.196-android14-11-gf2aa4cc3e893` |
| Root | Magisk, tested with 30.7 |
| Display | A Dolby Vision TV using display-led (sink-led) Dolby Vision |
| Player | VLC FEL 0.2.26 for ARMv7, verified with this module. [VLC FEL release](https://github.com/djnice/vlc-fel-android/releases/tag/v0.2.26-poc) |

## Install

1. Download the [2024 Magisk module ZIP](https://github.com/mihir-io/Onn4KPro2024-DolbyVision-FEL/releases/download/v2026.12.13.2-jarvis/onn-dvfel-jarvis-16202347-magisk.zip).
2. On the rooted onn, open **Magisk → Modules → Install from storage** and select the ZIP.
3. Reboot. The service checks the device and firmware before loading the kernel module.

To install from a computer with ADB connected to the onn, run the following commands with the
downloaded ZIP in the current directory.

```sh
adb push onn-dvfel-jarvis-16202347-magisk.zip /sdcard/Download/
adb shell "su -c 'magisk --install-module /sdcard/Download/onn-dvfel-jarvis-16202347-magisk.zip'"
```

After Magisk reports a successful installation, reboot with `adb reboot`.

For compatibility checks, playback verification, and removal instructions, see the
[2024 installation guide](docs/jarvis.md).

## Tested

Module version `2026.12.13.2` passed 29 ioctl checks. After a Magisk reboot, VLC FEL played
the red FEL test pattern, a Blu-ray credits excerpt, and the rotating-gradient clip over HTTP
at 4K 60 Hz in display-led Dolby Vision. The FEL pass message stayed stable, the credits were
readable, and the figure encoded in the gradient clip’s enhancement layer was visible.
[Validation details](docs/jarvis.md#validation)

## Building from source

The 2024 build uses the exact stock kernel configuration and symbol versions for firmware
`16202347`. The guide lists the required inputs and commands to build the kernel module and
package the Magisk ZIP. [2024 build instructions](docs/jarvis.md#building)

## Credits and license

This project adapts kushmint’s onn Dolby Vision FEL module and Magisk packaging for the 2024
onn 4K Pro. [kushmint/ONN4k-Dolby-Vision-FEL](https://github.com/kushmint/ONN4k-Dolby-Vision-FEL)

- djnice developed the original Android `dvfel` driver and VLC FEL. Team CoreELEC contributed to
  its playback library. [VLC FEL for Android](https://github.com/djnice/vlc-fel-android)
- signde ported the driver to the Fire TV Cube 3 and developed FEL player ports.
  [Fire TV passthrough](https://github.com/signde/firetv-passthrough)
- quietvoid develops libdovi, used in the FEL playback and test tools.
  [dovi_tool](https://github.com/quietvoid/dovi_tool)

The project is licensed under GPL-2.0-or-later. [License](LICENSE) · [Notices](NOTICE.md)
