# ammonite-initramfs

Early initramfs hardware preload for Ammonite OS, decoupled from `ammonite-splash`.

- `/usr/lib/dracut/modules.d/80ammonite-initramfs/module-setup.sh`: adds `snd-seq` and the safe
  ALSA/DRM modules to the initrd (only those that exist for the target kernel).
- `/usr/lib/dracut/dracut.conf.d/80-ammonite-initramfs.conf`: enables the module on every rebuild.
- `ammonite-initramfs-preload.service` (initrd only): wanted by `systemd-udevd.service` and ordered
  `Before=systemd-udevd.service systemd-udev-trigger.service ammonite-splash.service`. It runs
  `/usr/lib/ammonite-initramfs/ammonite-initramfs-preload`, which loads `snd-seq`, HDA/USB audio and
  codecs, and each PCI display controller's driver by modalias.

Why: `/etc/modprobe.d/alsa-base.conf` makes `install snd` run `modprobe snd-seq`; without `snd-seq`
in the initrd that fails with retcode 1, and the sound drivers were otherwise left to race udev
coldplug against storage/ZFS/GPU (boot chime about 10 s after the animation on Tower5810, 2026-12-18).

Safety invariant: allowlist only. Never preloads PERC/RAID/HBA/storage/ZFS drivers
(`mpt3sas`, `mpt2sas`, `megaraid_sas`, `ahci`, `nvme`, `zfs`, `spl`, `md_*`, `dm_*`, `scsi_*`).

Overrides: optional `/etc/default/ammonite-initramfs`.

Check after a reboot:

    journalctl -b -k | grep -i "modprobe.*retcode"
    journalctl -b -o short-monotonic | grep -Ei "ammonite-initramfs|ammonite-splash|snd"
    lsinitrd /boot/initrd.img-$(uname -r) | grep -E "snd-seq|ammonite-initramfs"

## Unified driver policy and live boots (0.2.0)

ammonite-initramfs is the only owner of the early display, audio and USB/HID driver lists.
The older AMMONITE_SPLASH_DRM_MODULES, AMMONITE_SPLASH_SOUND_MODULES,
AMMONITE_SPLASH_SOUND_COMMON, AMMONITE_SPLASH_PRELOAD and AMMONITE_SPLASH_PRELOAD_EXTRA
settings in /etc/default/ammonite-splash are still read here for compatibility; new settings
belong in /etc/default/ammonite-initramfs.

96ammonite-live-zfs lets the same initrd contain zfs, indiana-be and dmsquash-live.
On root=live:... or rd.live.image, the live root is preserved, the zfs module is loaded,
and automatic ZFS imports are skipped until the user imports a pool in Ammonite Recovery.
Installed ZFS roots boot as before.
