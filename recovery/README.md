# ammonite-recovery

Graphical universal recovery root and ZFS snapshot selector for Ammonite OS
(`webaugur/ammonite#41`), written in Rust with `egui` / `eframe` (`glow` backend).

## Capabilities

- **Discovery (read-only by default):**
  - ZFS pools (imported via `zpool list` and unimported via `zpool import` when root)
  - ZFS Boot Environments and snapshots (`org.zfsbootmenu:*` properties, creation timestamps, used/refer sizes)
  - Non-ZFS Linux roots (`ext4`, `btrfs`, `xfs`, `f2fs`, `LUKS`, `LVM`, `mdraid` via `lsblk --json`)
  - Local `/boot` kernels vs **Live ISO kernel fallback** when a target's ESP/UKI/initrd is missing or damaged
  - EFI boot entries (`efibootmgr`, read-only)
- **Recovery Actions (always modal-confirmed, no shell interpolation):**
  - **Boot (`kexec`)**: previews exact kernel, initrd, command line, and `kexec -l` / `sync` / `kexec -e` commands
  - **Clone / Restore ZFS Snapshot**: creates a writable boot environment dataset with optional `zfs promote` and `org.zfsbootmenu:active=on`
  - **Mount Root / Snapshot**: Read-Only by default (explicit opt-in for Read-Write) under `/mnt/ammonite-recovery/<slug>`
- **CLI & Testing Modes:**
  - `ammonite-recovery --list`
  - `ammonite-recovery --json`
  - `ammonite-recovery --dry-run`
  - `ammonite-recovery --mock-fixture [path.json]`

## Live Desktop & Future Early-Boot KMS Mode

`ammonite-recovery` runs on the Ammonite Live ISO desktop (Wayland/X11 with OpenGL or Mesa `llvmpipe` software fallback) and serves as the shared UI and discovery/kexec core for an optional early-boot KMS recovery entry on the Live ISO.
