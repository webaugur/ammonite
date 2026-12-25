# ammonite-verity

Dracut module (`95ammonite-verity`) providing fail-closed SHA-256 `dm-verity`
verification for the Ammonite Live ISO squashfs under `dracut` + `70dmsquash-live`
(replacing the legacy `initramfs-tools` + `casper` hook from `verity-respin.sh`,
tracked in `webaugur/ammonite#41`).

## How it works

- `module-setup.sh` never auto-activates on host-only installed desktop builds
  (`[[ $hostonly ]] && return 1`). Include it explicitly in Live ISO initrds with
  `dracut --add ammonite-verity`.
- At boot, `parse-ammonite-verity.sh` (`cmdline/35`) and
  `ammonite-verity-genrules.sh` (`pre-udev/35`) activate **only** when `root=live:...`
  is set **and** at least one verity trigger is present:
  - `ammonite.verity_roothash=<64hex>` or `rd.ammonite.verity_roothash=<64hex>`
  - `ammonite.verity=1` or `rd.ammonite.verity=1`
  - `/conf/ammonite-verity.roothash` (cpio-appended to the initrd) or `/etc/ammonite-verity.roothash`
- When active, `99-live-squash.rules` is routed to `/sbin/ammonite-verity-live-root`,
  which mounts the live ISO at `/run/initramfs/ammonite-verity-media`, validates and
  cross-checks the root hash (fail-closed if initrd and cmdline disagree), opens
  `/dev/mapper/ammonite-rootfs` via `veritysetup open`, checks `dmsetup status` for
  `verity V`, and execs `/sbin/dmsquash-live-root /dev/mapper/ammonite-rootfs`.
- On normal ZFS/ext4/btrfs installed systems, every hook is a no-op.

## Kernel command line parameters

- `root=live:CDLABEL=AMMONITE_2604 rd.live.image rd.live.dir=casper rd.live.squashimg=filesystem.squashfs rd.live.overlay.overlayfs=1`
- `ammonite.verity=1` (or `rd.ammonite.verity=1`)
- `ammonite.verity_roothash=<64-char-lowercase-hex>` (or `rd.ammonite.verity_roothash=...`)
- Optional: `ammonite.verity_hash=<path-on-iso>` (default: `<squashfs%.squashfs>.verity`)

## Offline verification CLI

```bash
ammonite-verity-verify --data filesystem.squashfs --hash filesystem.verity \
  --roothash-file /path/to/verity-roothash.txt
```
