# ammonite-zboot

ZFSBootMenu behind systemd-boot for Ammonite OS, **Option 1: bridge mode**
(webaugur/ammonite#24).

## Why bridge mode

Ubuntu's ZFS installer puts kernels and initrds on a separate pool, `bpool`
(`bpool/BOOT/ubuntu_cortt9`), mounted at `/boot`. That exists only because GRUB
could not read modern OpenZFS features on `rpool`. Because `bpool` is mounted
*on top of* `/boot`, the `/boot` directory inside the root dataset
(`rpool/ROOT/ubuntu_cortt9/boot`) is hidden and empty.

ZFSBootMenu runs a real Linux kernel with full OpenZFS. It ignores `bpool` and
looks for kernels in `/boot` inside each boot environment, so one snapshot or
rollback of the root dataset keeps `/`, the kernel and the initrd together.
On Tower5810, ZFSBootMenu v3.1.0 rendered correctly, imported `rpool`, found
`rpool/ROOT/ubuntu_cortt9`, and reported no kernels: exactly this split-`bpool`
behaviour.

Bridge mode keeps `bpool` mounted at `/boot`, so the existing boot paths stay
exactly as they are:

* `Boot0003` Ubuntu GRUB (`\EFI\ubuntu\shimx64.efi`)
* `Boot0004` Ammonite Direct EFI (`\EFI\Linux\ammonite-current.efi`)
* `Boot0005` Ammonite Direct EFI previous (`\EFI\Linux\ammonite-previous.efi`)

and mirrors the kernel artifacts into the hidden `/boot` of the root dataset.
Without `--set-default`, `ammonite-zboot-setup` never changes `BootOrder`; the
systemd-boot entry is tested with a one-shot `BootNext`. With `--set-default`
it makes systemd-boot (and so ZFSBootMenu) the firmware default as well.

## What the package ships

| Path | Purpose |
|---|---|
| `/usr/sbin/ammonite-zboot-setup` | Explicit admin tool: ESP files, loader entries, ZBM images, ZFS properties, NVRAM entry, sync |
| `/usr/sbin/ammonite-zboot-sync` | Mirror `vmlinuz-*`, `initrd.img-*`, `config-*`, `System.map-*` from `/boot` into the root dataset's hidden `/boot` |
| `/usr/sbin/ammonite-zboot-snapshot` | Daily snapshot of the active root dataset, pruning only its own `@zbm-daily-*` snapshots |
| `/etc/kernel/postinst.d/zz-ammonite-zboot` | Re-sync after a kernel install |
| `/etc/kernel/postrm.d/zz-ammonite-zboot` | Re-sync after a kernel removal |
| `/etc/initramfs/post-update.d/zz-ammonite-zboot` | Re-sync after an initrd rebuild |
| `/lib/systemd/system/ammonite-zboot-snapshot.{service,timer}` | Daily timer (not enabled on install) |
| `/etc/default/ammonite-zboot` | Defaults: pinned ZBM v3.1.0 names/SHA-256, `SNAPSHOT_KEEP=14`, `SYNC_ENABLED=1` |

The upstream ZFSBootMenu EFI images (about 64 MiB and 84 MiB) are **not**
bundled. `ammonite-zboot-setup` copies them from a local directory or downloads
the pinned v3.1.0 files and checks their SHA-256.

The hooks always exit 0, like `zz-ammonite-uki`, so a sync problem can never
fail an `apt` kernel update. On non-ZFS systems, and when `/boot` is not a
separate mount, the sync exits 0 with a message.

## Why the `systemd-boot` apt package is not used

The `systemd-boot` package installs `systemd-bootx64.efi` onto the ESP and
registers an NVRAM entry from its maintainer scripts. Ammonite only needs the
binary, which `systemd-boot-efi` already ships at
`/usr/lib/systemd/boot/efi/systemd-bootx64.efi`. `ammonite-zboot` depends on
`systemd-boot-efi`, not `systemd-boot`, and copies that binary itself.

## Usage

Preview everything without changing anything:

```bash
ammonite-zboot-setup --dry-run --zbm-dir /home/user/zbm-test
```

As a normal user the dry run cannot bind-mount `/`, so the sync part only lists
the artifacts in `/boot`. For the full copy/skip/remove plan:

```bash
sudo ammonite-zboot-sync --dry-run --verbose
```

Apply, using the verified ZFSBootMenu images already downloaded:

```bash
sudo ammonite-zboot-setup --zbm-dir /home/user/zbm-test
```

Or download the pinned v3.1.0 images instead:

```bash
sudo ammonite-zboot-setup --fetch-zbm
```

What setup does:

1. Verifies the ZFSBootMenu release and recovery images by SHA-256.
2. Copies `systemd-bootx64.efi` to `<ESP>/EFI/systemd/`, the ZBM release image
   to `<ESP>/EFI/zbm/vmlinuz.efi` and the recovery image to
   `<ESP>/EFI/zbm/vmlinuz-recovery.efi`.
3. Writes `<ESP>/loader/loader.conf` (`timeout 5`, `console-mode keep`) and
   keeps the existing `default` unless `--set-default` (then
   `zfsbootmenu.conf`, in `loader.conf` and in the firmware `BootOrder`). Adds `loader/entries/ammonite-current.conf` and
   `ammonite-previous.conf` only if missing, and writes the two ZFSBootMenu
   entries. Other entries, such as `ammonite-fulldracut-test.conf`, are kept.
4. If no NVRAM entry points at `\EFI\systemd\systemd-bootx64.efi`, creates one
   with `efibootmgr --create-only`. The disk and partition are derived from
   `findmnt -no SOURCE <ESP>`, `lsblk -no PKNAME` and
   `/sys/class/block/<part>/partition`, so it does not matter whether the ESP
   is `sdb1`, `sdd1` or `nvme0n1p1`. Without `--set-default`, `BootOrder` is
   never changed. An existing systemd-boot entry is reused, never deleted or
   recreated (so a label such as "systemd-boot test" stays as it is).
5. Only with `--set-default`: moves the systemd-boot NVRAM entry to the front
   of `BootOrder` with `efibootmgr --bootorder`, keeping every other entry
   behind it in its current order (for example
   `0004,0005,0003,0002,0000,0001` becomes `0006,0004,0005,0003,0002,0000,0001`).
   If it is already first, nothing is changed. `--set-default` cannot be
   combined with `--skip-efi`.
6. Sets on the parent of the active root dataset (for example `rpool/ROOT`, so
   the boot environment and future ones inherit them):
   * `org.zfsbootmenu:rootprefix="root=ZFS="`
   * `org.zfsbootmenu:commandline=` the contents of `/etc/kernel/cmdline`
     (fallback `/proc/cmdline`) without `root=`, `BOOT_IMAGE=` and `initrd=`
     tokens, which keeps `crashkernel=`, `usbcore.quirks=`, `quiet splash`.
7. Runs `ammonite-zboot-sync`.
8. Prints the one-shot test command, for example:

```bash
sudo efibootmgr --bootnext 0006 && sudo reboot
```

If the ZFSBootMenu images are already installed on the ESP
(`<ESP>/EFI/zbm/vmlinuz.efi` and `vmlinuz-recovery.efi`) and match the pinned
SHA-256, neither `--zbm-dir` nor `--fetch-zbm` is needed:

```bash
ammonite-zboot-setup --dry-run --set-default
sudo ammonite-zboot-setup --set-default
```

Other options: `--esp DIR`, `--skip-efi`, `--skip-props`, `--skip-sync`.

## ammonite-zboot-sync

```bash
sudo ammonite-zboot-sync --dry-run --verbose
sudo ammonite-zboot-sync
```

* Does nothing (exit 0) if `/` is not ZFS, or if `/boot` is not a separate
  mountpoint (Phase 2 already done), or if `SYNC_ENABLED=0`.
* Exposes the hidden `/boot` with a non-recursive `mount --bind /` on a private
  temporary directory inside a private mount namespace (`unshare --mount`), so
  the temporary mount never appears in the host mount table. It refuses to
  continue if that `<tmp>/boot` is a mountpoint or is not on the root dataset.
* Copies only regular files named `vmlinuz-*`, `initrd.img-*`, `config-*` and
  `System.map-*` (symlinks such as `/boot/vmlinuz` are skipped), atomically via
  a temporary file and `mv`. Unchanged files are skipped.
* Removes only stale files with those names that no longer exist in `/boot`.
  Any other file in the hidden `/boot` is left alone.
* Refuses if the destination would be left with less than `SYNC_MIN_FREE_MB`
  (256 MiB) free, unless `--force`.
* Test mode without mounts: `--root-dir DIR --boot-dir DIR` copies from
  `--boot-dir` into `DIR/boot`.

## Daily snapshots

The timer is opt-in (installing the package does not enable it):

```bash
sudo systemctl enable --now ammonite-zboot-snapshot.timer
sudo ammonite-zboot-snapshot --dry-run
```

It creates `<root-dataset>@zbm-daily-<UTC timestamp>` and keeps the newest
`SNAPSHOT_KEEP` (14) snapshots with that prefix on that exact dataset.
`beadm-apt-*`, `nanny-weekly-*`, `autosnap_*` and all other snapshots are never
touched. The snapshot is not recursive by default; set `SNAPSHOT_RECURSIVE=1`
to include child datasets (`usr`, `var`, `srv`).

## Troubleshooting

* ZFSBootMenu says it cannot find kernels: run `sudo ammonite-zboot-sync`,
  then `sudo ammonite-zboot-sync --dry-run --verbose` to confirm 0 copies are
  pending.
* Check the properties: `zfs get org.zfsbootmenu:commandline,org.zfsbootmenu:rootprefix rpool/ROOT`.
* The root prefix must be `root=ZFS=` on Ubuntu-style ZFS roots.
* systemd-boot lists the UKIs in `\EFI\Linux` twice if both auto-discovery and
  the loader entries are present. This is harmless.
* Removing the package leaves ESP files, NVRAM entries, ZFS properties and
  mirrored kernels in place.

## Phase 2: retiring bpool later

Once ZFSBootMenu has been the daily driver for a while:

1. Confirm ZFSBootMenu boots the current root and an older `@zbm-daily-*` or
   `beadm-apt-*` snapshot.
2. Make systemd-boot the firmware default only when you choose to
   (`efibootmgr -o ...`), keeping `Boot0004`/`Boot0005` as fallbacks.
3. The mirrored kernels are already in `rpool/ROOT/<be>/boot`; verify them
   through a bind mount of `/`.
4. Remove the `/boot` entry for `bpool` from `/etc/fstab`, unmount `/boot`, and
   export or destroy `bpool` after a backup. `/boot` is then the directory in
   the root dataset, and `/boot/efi` mounts on top of it.
5. `ammonite-zboot-sync` then detects that `/boot` is not a separate mount and
   does nothing. `ammonite-uki` reads `/boot/vmlinuz-*` and keeps working.
6. Optionally remove the old `bpool` partition.

Phase 2 is not automated by 0.1.0.

## Hidden boot menus and automatic mirroring (0.1.2-1)

Normal boots hide both systemd-boot (timeout 0) and ZFSBootMenu
(zbm.timeout=0). ZFSBootMenu automatically boots the pool's bootfs; if it is
unset, the package sets it to the current root dataset. The newest kernel with a
matching initrd is used, and saved org.zfsbootmenu:kernel pins are cleared.

To open the menu, hold **Space** while the computer starts, then select
**ZFSBootMenu 3.1.0 (show menu)**. From the running system:

```bash
sudo systemctl reboot --boot-loader-entry=zfsbootmenu-menu.conf
```

The recovery entry remains unchanged. Preview or reapply these defaults with:

```bash
ammonite-zboot-defaults --dry-run
sudo ammonite-zboot-defaults
```

Direct dracut --force does not run /etc/initramfs/post-update.d.
ammonite-zboot-sync.path therefore watches /boot; APT also syncs after each
transaction, and ammonite-zboot-shutdown.service syncs before shutdown.
