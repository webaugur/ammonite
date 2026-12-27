#!/usr/bin/env bash
# Build ammonite-initramfs (Architecture: all): early initramfs display/audio driver preload,
# decoupled from ammonite-splash. See webaugur/ammonite epic #40.
#
# Ships:
#   /usr/lib/dracut/modules.d/80ammonite-initramfs/module-setup.sh
#   /usr/lib/dracut/dracut.conf.d/80-ammonite-initramfs.conf
#   /usr/lib/ammonite-initramfs/ammonite-initramfs-preload
#   /usr/lib/ammonite-initramfs/ammonite-initramfs-preload.service
# postinst/postrm: on a running systemd system (not a chroot), rebuild the initrd the same way
#   ammonite-splash does (dracut --force, else update-initramfs -u) and the UKI
#   (/usr/local/sbin/ammonite-uki --build-only --quiet) when that helper exists. Failures only warn.
#
# Usage: packaging/build-ammonite-initramfs.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/initramfs"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-initramfs
DEBVER="${AMMONITE_DEBVER:-0.2.1-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

rm -rf "$ROOT"
install -d "$ROOT/DEBIAN" \
  "$ROOT/usr/lib/dracut/modules.d/80ammonite-initramfs" \
  "$ROOT/usr/lib/dracut/modules.d/96ammonite-live-zfs" \
  "$ROOT/usr/lib/systemd/system-generators" \
  "$ROOT/usr/lib/dracut/dracut.conf.d" \
  "$ROOT/usr/lib/ammonite-initramfs" \
  "$ROOT/usr/share/doc/$PKG"

install -m 755 "$SRC/module-setup.sh" "$ROOT/usr/lib/dracut/modules.d/80ammonite-initramfs/module-setup.sh"
install -m 644 "$SRC/80-ammonite-initramfs.conf" "$ROOT/usr/lib/dracut/dracut.conf.d/80-ammonite-initramfs.conf"
install -m 755 "$SRC/ammonite-initramfs-preload" "$ROOT/usr/lib/ammonite-initramfs/ammonite-initramfs-preload"
install -m 644 "$SRC/ammonite-initramfs-preload.service" "$ROOT/usr/lib/ammonite-initramfs/ammonite-initramfs-preload.service"
install -m 755 "$SRC"/96ammonite-live-zfs/* "$ROOT/usr/lib/dracut/modules.d/96ammonite-live-zfs/"
chmod 644 "$ROOT/usr/lib/dracut/modules.d/96ammonite-live-zfs/ammonite-live-zfs-lib.sh"
# The same generator protects the live root after switch-root; installed ZFS boots are unaffected.
install -m 755 "$SRC/96ammonite-live-zfs/ammonite-live-zfs-generator" "$ROOT/usr/lib/systemd/system-generators/ammonite-live-zfs-generator"
install -m 755 "$SRC/ammonite-initramfs-quiet-cmdline" "$ROOT/usr/lib/ammonite-initramfs/ammonite-initramfs-quiet-cmdline"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"
if [ -f "$REPO/LICENSE" ]; then
  install -m 644 "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
else
  printf 'Copyright: 2026 David L Norris <dave@webaugur.com>\n' > "$ROOT/usr/share/doc/$PKG/copyright"
fi
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
ammonite-initramfs (0.2.1-1) resolute; urgency=medium

  * Mirror the rebuilt initrd for ZFSBootMenu after running dracut directly.

 -- David L Norris <dave@webaugur.com>  $(date -R)

ammonite-initramfs (0.2.0-1) resolute; urgency=medium

  * Add 96ammonite-live-zfs: zfs and indiana-be can stay in the unified initrd;
    live boots keep the dmsquash-live root, load zfs, and skip automatic pool
    imports in both the initrd and the live root (webaugur/ammonite#41).
  * Take over all early display, audio and USB/HID driver lists from
    ammonite-splash; existing /etc/default/ammonite-splash overrides still work
    (webaugur/ammonite#40). Storage drivers remain excluded.
  * On splash boots, hide the VT cursor and lower the console log level before
    loading display drivers; add quiet arguments to /etc/kernel/cmdline and
    existing ZFSBootMenu command lines once, preserving explicit settings
    (webaugur/ammonite#15).
  * Remove the initramfs-tools fallback.

 -- David L Norris <dave@webaugur.com>  $(date -R)

ammonite-initramfs (0.1.0-1) resolute; urgency=medium

  * Phase 1 of the ammonite-initramfs epic (#40): dracut module 80ammonite-initramfs
    includes snd-seq, so the initrd "install snd" hook in alsa-base.conf no longer
    fails with retcode 1, and adds safe ALSA (HDA, USB audio, codecs) and DRM modules.
  * Initrd-only ammonite-initramfs-preload.service, wanted by systemd-udevd.service
    and ordered before it, loads snd-seq, the audio drivers and each PCI display
    controller's driver before udev coldplug and before ammonite-splash starts.
  * Allowlist only: never preloads PERC/RAID/HBA/storage/ZFS drivers.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
  # One-time migration (#15), so an administrator can remove the arguments later.
  if [ -z "$2" ] || dpkg --compare-versions "$2" lt 0.2.0-1; then
    /usr/lib/ammonite-initramfs/ammonite-initramfs-quiet-cmdline || echo "ammonite-initramfs: could not update kernel command line" >&2
  fi
  if [ -d /run/systemd/system ] && ! ischroot 2>/dev/null; then
    if command -v dracut >/dev/null 2>&1; then
      dracut --force || echo "ammonite-initramfs: dracut --force failed; initrd not rebuilt" >&2
    fi
    if [ -x /usr/sbin/ammonite-zboot-sync ]; then
      /usr/sbin/ammonite-zboot-sync --quiet || echo "ammonite-initramfs: ZFSBootMenu mirror sync failed; run: sudo ammonite-zboot-sync" >&2
    fi
    if [ -x /usr/local/sbin/ammonite-uki ]; then
      /usr/local/sbin/ammonite-uki --build-only --quiet || echo "ammonite-initramfs: UKI rebuild failed; run: sudo /usr/local/sbin/ammonite-uki --build-only" >&2
    fi
  fi
fi
exit 0
EOS

cat > "$ROOT/DEBIAN/postrm" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = remove ] || [ "$1" = purge ]; then
  if [ -d /run/systemd/system ] && ! ischroot 2>/dev/null; then
    if command -v dracut >/dev/null 2>&1; then
      dracut --force || echo "ammonite-initramfs: dracut --force failed; initrd not rebuilt" >&2
    fi
    if [ -x /usr/sbin/ammonite-zboot-sync ]; then
      /usr/sbin/ammonite-zboot-sync --quiet || echo "ammonite-initramfs: ZFSBootMenu mirror sync failed; run: sudo ammonite-zboot-sync" >&2
    fi
    if [ -x /usr/local/sbin/ammonite-uki ]; then
      /usr/local/sbin/ammonite-uki --build-only --quiet || echo "ammonite-initramfs: UKI rebuild failed" >&2
    fi
  fi
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"
find "$ROOT/usr" -type d -exec chmod 755 {} +

SIZE="$(du -ks "$ROOT/usr" | awk '{print $1}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: dracut-core | dracut, kmod, systemd
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: early initramfs display and audio driver preload for Ammonite
 Adds the dracut module 80ammonite-initramfs, which puts snd-seq and the safe
 built-in ALSA and DRM drivers into the initrd, and an initrd-only service that
 loads them before udev coldplug and before ammonite-splash starts. This fixes
 the initrd "install snd" failure (modprobe snd-seq, retcode 1) and lets the
 boot chime start together with the boot animation.
 .
 Allowlist only: PERC/RAID/HBA/storage/ZFS drivers (mpt3sas, mpt2sas,
 megaraid_sas, ahci, nvme, zfs, spl, md_*, dm_*, scsi_*) are never preloaded.
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
