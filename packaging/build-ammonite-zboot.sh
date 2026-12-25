#!/usr/bin/env bash
# Build ammonite-zboot (Architecture: all): ZFSBootMenu behind systemd-boot,
# Option 1 bridge mode (webaugur/ammonite#24).
#
# Ships:
#   /usr/sbin/ammonite-zboot-setup
#   /usr/sbin/ammonite-zboot-sync
#   /usr/sbin/ammonite-zboot-snapshot
#   /etc/kernel/postinst.d/zz-ammonite-zboot
#   /etc/kernel/postrm.d/zz-ammonite-zboot
#   /etc/initramfs/post-update.d/zz-ammonite-zboot
#   /usr/lib/systemd/system/ammonite-zboot-snapshot.service
#   /usr/lib/systemd/system/ammonite-zboot-snapshot.timer
#   /etc/default/ammonite-zboot (conffile)
#   /usr/share/doc/ammonite-zboot/README.md
#
# The upstream ZFSBootMenu EFI images are not bundled; ammonite-zboot-setup
# copies or downloads the pinned v3.1.0 images and verifies their SHA-256.
# postinst only runs daemon-reload. It does not enable the snapshot timer and
# never runs ammonite-zboot-setup.
#
# Usage: packaging/build-ammonite-zboot.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/zboot"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-zboot
DEBVER="${AMMONITE_DEBVER:-0.1.1-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

bash -n "$SRC/ammonite-zboot-setup" "$SRC/ammonite-zboot-sync" "$SRC/ammonite-zboot-snapshot"
sh -n "$SRC/hooks/zz-ammonite-zboot"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/sbin" \
  "$ROOT/etc/default" \
  "$ROOT/etc/kernel/postinst.d" \
  "$ROOT/etc/kernel/postrm.d" \
  "$ROOT/etc/initramfs/post-update.d" \
  "$ROOT/usr/lib/systemd/system" \
  "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$SRC/ammonite-zboot-setup" "$ROOT/usr/sbin/ammonite-zboot-setup"
install -m 755 "$SRC/ammonite-zboot-sync" "$ROOT/usr/sbin/ammonite-zboot-sync"
install -m 755 "$SRC/ammonite-zboot-snapshot" "$ROOT/usr/sbin/ammonite-zboot-snapshot"
install -m 755 "$SRC/hooks/zz-ammonite-zboot" "$ROOT/etc/kernel/postinst.d/zz-ammonite-zboot"
install -m 755 "$SRC/hooks/zz-ammonite-zboot" "$ROOT/etc/kernel/postrm.d/zz-ammonite-zboot"
install -m 755 "$SRC/hooks/zz-ammonite-zboot" "$ROOT/etc/initramfs/post-update.d/zz-ammonite-zboot"
install -m 644 "$SRC/systemd/ammonite-zboot-snapshot.service" "$ROOT/usr/lib/systemd/system/ammonite-zboot-snapshot.service"
install -m 644 "$SRC/systemd/ammonite-zboot-snapshot.timer" "$ROOT/usr/lib/systemd/system/ammonite-zboot-snapshot.timer"
install -m 644 "$SRC/ammonite-zboot.default" "$ROOT/etc/default/ammonite-zboot"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"

echo "/etc/default/ammonite-zboot" > "$ROOT/DEBIAN/conffiles"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * --set-default now updates both loader.conf (default zfsbootmenu.conf) and
    the UEFI BootOrder: the systemd-boot NVRAM entry moves to the front and
    every other entry stays behind it in its current order as fallback
    (webaugur/ammonite#24). Runs without --set-default still never change
    BootOrder. --set-default together with --skip-efi is rejected.
  * Fixed detection of an existing systemd-boot NVRAM entry: the efibootmgr
    output was passed to printf as part of its format string, so backslashes
    were consumed and the entry was not matched (setup could plan a duplicate).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.1.0-1) stable; urgency=medium

  * Initial release (webaugur/ammonite#24), Option 1 bridge mode: ZFSBootMenu
    v3.1.0 behind systemd-boot while bpool stays mounted at /boot and the
    Ubuntu GRUB and Ammonite Direct EFI boot entries stay intact.
  * ammonite-zboot-sync mirrors kernels/initrds from /boot into the hidden
    /boot of the ZFS root dataset, via kernel and initramfs hooks.
  * ammonite-zboot-setup (explicit, --dry-run) installs systemd-boot and the
    pinned ZFSBootMenu images on the ESP, writes loader entries, sets
    org.zfsbootmenu:* properties, and creates a systemd-boot NVRAM entry with
    --create-only without changing BootOrder.
  * ammonite-zboot-snapshot daily timer (opt-in) keeps the newest 14
    @zbm-daily-* snapshots of the root dataset.
  * README documents Phase 2: retiring bpool later.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ] && [ -d /run/systemd/system ]; then
  systemctl daemon-reload >/dev/null 2>&1 || true
fi
if [ "$1" = "configure" ]; then
  echo "ammonite-zboot: preview with: ammonite-zboot-setup --dry-run --zbm-dir /home/user/zbm-test"
  echo "ammonite-zboot: then run:     sudo ammonite-zboot-setup --zbm-dir /home/user/zbm-test"
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst"
sh -n "$ROOT/DEBIAN/postinst"

cat > "$ROOT/DEBIAN/postrm" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
  if [ -d /run/systemd/system ]; then
    systemctl daemon-reload >/dev/null 2>&1 || true
  fi
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postrm"
sh -n "$ROOT/DEBIAN/postrm"

find "$ROOT/usr" "$ROOT/etc" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END{print s}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: zfsutils-linux, systemd, systemd-boot-efi, efibootmgr, util-linux, coreutils, curl, bash
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: ZFSBootMenu behind systemd-boot for Ammonite OS (bridge mode)
 Sets up ZFSBootMenu behind systemd-boot while Ubuntu's separate bpool stays
 mounted at /boot and the existing GRUB and Ammonite Direct EFI boot entries
 stay intact (webaugur/ammonite#24, Option 1).
 .
 ammonite-zboot-sync mirrors kernels and initrds from /boot into the hidden
 /boot inside the ZFS root dataset, where ZFSBootMenu looks for them, and
 kernel/initramfs hooks keep the mirror current. ammonite-zboot-setup is an
 explicit admin tool (with --dry-run) that installs systemd-boot and the
 pinned ZFSBootMenu images on the EFI System Partition, writes loader
 entries, sets org.zfsbootmenu:* properties and creates a systemd-boot NVRAM
 entry without changing BootOrder. An opt-in daily timer snapshots the root
 dataset and prunes only its own zbm-daily snapshots.
 .
 The upstream ZFSBootMenu EFI images are not bundled. The systemd-boot apt
 package is not required; the binary comes from systemd-boot-efi.
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
