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
