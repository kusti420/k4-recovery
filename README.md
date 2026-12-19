# k4 recovery

A custom recovery for the Samsung Galaxy A52s 5G (a52sxq), built on the
LineageOS 24.0 recovery. It keeps the LineageOS install path and adds a touch
UI, /data decryption, partition backups, a terminal and themes.

## Features

- **/data decryption** with the screen lock you use in Android: PIN, password
  or pattern. You can skip it; everything else still works.
- **Automount**: /data, microSD and USB storage mount at start ("Mount at
  start" in Settings). vendor, product and odm from `super` mount read-only.
- **20 themes** with a picker (Advanced → Theme): thumbnail gallery, full-screen
  preview, Apply / Cancel. The choice survives reboots.
- **Install**: flash a zip from storage, queue several zips and flash them in
  order, or use `adb sideload`. Progress, steps and the result show in the
  Activity panel.
- **Backup and restore** of partition images (boot, recovery, dtbo,
  vendor_boot, efs; optionally sec_efs and super) to microSD or USB storage,
  with a SHA-256 manifest checked before every restore. efs and other identity
  partitions need a second confirmation before they are written.
- **Terminal**, a console in the Activity panel, and a log viewer.
- **File manager**, mount / unmount, wipe cache, format data.
- **Settings**: theme, mount at start, screen dim and more.
- **adb**: "Enable ADB" in the menu; `adb shell` and `adb sideload` work.

## Supported device and firmware

| Device / ROM | Status |
|---|---|
| A52s 5G (SM-A528B, a52sxq) on the One UI 9 port | Developed and tested on it |
| A52s 5G on LineageOS | Untested |
| A52s 5G on stock Samsung firmware | Untested |
| Any other phone, including the A52 4G and A52 5G | Not supported: do not flash |

An unlocked bootloader is required.

## Install

Full steps and warnings: [docs/INSTALL.md](docs/INSTALL.md). In short:

- **Odin**: `tar -cf recovery.tar recovery.img`, flash it in the AP slot with
  Auto Reboot off, then boot straight to recovery with the keys.
- **Root**: `dd if=recovery.img of=/dev/block/by-name/recovery` as root, then
  `reboot recovery`.
- **TWRP or another recovery**: Install → Install Image → `recovery.img` →
  Recovery partition.

## Back to stock

Flash the stock `recovery.img` from the AP file of the **exact** firmware
version on your phone (in a tar, Odin's AP slot), or the whole stock firmware
of that version. Never flash firmware from another version or region.

## Known limitations

- No MTP. Copy files with adb push / pull, microSD or USB storage
  ([docs/MTP.md](docs/MTP.md)).
- Backups are raw partition images only: no /data or file-level backup.
- Images over 128 MiB (for example `super`) can be backed up but not restored
  from recovery.
- No fastboot flashing; Samsung phones use Odin.
- Decryption is tested only on the One UI 9 port.
- English only.

## Credits and licences

- [LineageOS](https://lineageos.org) and the Android Open Source Project
  recovery: Apache License 2.0 ([NOTICE](NOTICE)).
- minui DRM code by Intel and Tungsten Graphics: MIT ([NOTICE](NOTICE)).
- Inconsolata (built-in font) by Raph Levien and Cyreal: SIL OFL 1.1
  ([fonts/OFL.txt](fonts/OFL.txt)).
- Fonts baked into the themes, all SIL OFL 1.1, licence files in
  [tools/themes/fonts/](tools/themes/fonts/): Barlow Condensed, Inter,
  JetBrains Mono, Noto Sans Mono, Noto Serif, Nunito, Space Grotesk, VT323.

The original AOSP developer notes are in [docs/README-AOSP.md](docs/README-AOSP.md).
