# Installing k4 recovery

For the Samsung Galaxy A52s 5G (SM-A528B, a52sxq) only.

## Warnings

- **Never flash anything that raises the bootloader (binary) version.**
  Samsung's rollback protection is one-way: once it goes up you can never
  return to older firmware. This recovery does not touch it. Do not flash
  newer stock firmware just to install a recovery.
- Never flash firmware from another phone, model, version or region.
- The bootloader must be unlocked. A locked bootloader refuses the image.
- Back up your data first. Format data erases everything on /data.
- After an Odin flash, boot **straight into recovery**. A normal boot on stock
  firmware can put the stock recovery back.

## Keys

| What | Keys |
|---|---|
| Force reset (frozen phone, or to leave a mode) | Hold **Vol Down + Power** about 7 s |
| Recovery | Phone off, USB cable to a PC: hold **Vol Up + Power** until recovery appears |
| Download mode (Odin) | Phone off, USB cable to a PC: hold **Vol Up + Vol Down**, then Vol Up to continue |

From a running or frozen phone: hold Vol Down + Power, and the moment the
screen goes black, switch to Vol Up + Power.

## Method 1: Odin

1. Make a tar: `tar -cf recovery.tar recovery.img`.
2. Enter download mode and start Odin (Odin4 or Heimdall on Linux).
3. Put `recovery.tar` in the **AP** slot. Untick **Auto Reboot**.
4. Start. On PASS, force-reset with Vol Down + Power and switch at once to
   Vol Up + Power to land in recovery.

With Heimdall: `heimdall flash --RECOVERY recovery.img`. Always reboot the
phone afterwards; never leave it sitting in a finished Heimdall session.

## Method 2: from root

Copy `recovery.img` to `/sdcard/`, then in a root shell:

```sh
dd if=/sdcard/recovery.img of=/dev/block/by-name/recovery bs=4M && sync
reboot recovery
```

Check the partition name twice: writing the wrong one can brick the phone.

## Method 3: from TWRP (or this recovery)

Copy `recovery.img` to the phone, then Install → Install Image → pick the file
→ **Recovery**. Then Reboot → Recovery.

## First start

- If /data is locked with a PIN, password or pattern, recovery asks for it.
  Skip leaves /data locked; the rest works.
- Advanced → Theme picks a look.
- Enable ADB turns on adb shell and adb sideload.

## Back to stock recovery

Take `recovery.img.lz4` from the AP file of the **same firmware version** that
is on the phone, tar it, and flash it in Odin's AP slot, or flash the full
stock firmware of that same version.
