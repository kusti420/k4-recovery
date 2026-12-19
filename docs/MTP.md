# MTP in recovery: not built yet

Status: left out of the ux-twrp branch (2026-12-19). It is feasible, but it is
more than a page: it needs a gadget function, a responder process and a lock
against the file manager, and it can only be proven on a phone.

## What exists
- `etc/init.rc` sets up configfs gadget `g1` with `ffs.adb` and `ffs.fastboot`
  only. There is no `ffs.mtp` and no `mass_storage` function.
- AOSP's MTP responder (`frameworks/av/media/mtp`: MtpServer, MtpFfsHandle,
  MtpStorage) is in the platform tree. It needs an `IMtpDatabase`, which
  normally lives in Java (MediaProvider), so recovery must supply a small
  native one that walks the directory tree. TWRP does exactly that (twrpMtp).
- TWRP on this phone runs ffs MTP (`vendor.usb.use_ffs_mtp=1` in its log) with
  three storages (internal, microSD, USB OTG).

## What it needs
1. init.rc: `mkdir /config/usb_gadget/g1/functions/ffs.mtp`,
   `mkdir /dev/usb-ffs/mtp` + `mount functionfs mtp /dev/usb-ffs/mtp`, and an
   `on property:sys.usb.config=mtp,adb` block that links ffs.mtp and ffs.adb
   into `configs/b.1`, sets the MTP product id and writes the UDC.
2. A `recovery_mtp` binary: MtpServer + MtpFfsHandle + a native IMtpDatabase
   over `/data/media/0` (only when /data is mounted and decrypted) and the
   mounted public volumes. Files created over MTP get media_rw ownership and the
   right SELinux label (restorecon), or Android will not see them after boot.
3. A Mount page row "Enable MTP" that sets `sys.usb.config=mtp,adb`, and
   stops MTP before format data, wipe, backup restore, unmount or reboot.
4. A lock shared with the file manager and the backup page so the two never
   write the same tree at once.
5. sepolicy: the recovery domain needs the functionfs and media_rw rules for the
   new service.

## Cheaper alternative
USB mass storage of the microSD only: `functions/mass_storage.0/lun.0/file`
set to the card's block device (TWRP's "usb_mount"). Init.rc only, no
responder, but the card must be unmounted in recovery while the PC has it, and
internal storage cannot be shared that way.
