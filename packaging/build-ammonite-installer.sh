#!/usr/bin/env bash
# Build ammonite-installer (Architecture: all): Live ISO ZFS-root installer,
# EFI UKI helper, press-kit icon, and application/desktop launchers.
# Kept separate from ammonite-desktop so installed systems do not receive the
# "Install Ammonite OS" desktop icon. See webaugur/ammonite#46.
# Usage: packaging/build-ammonite-installer.sh [outdir]
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/installer"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-installer
DEBVER="${AMMONITE_DEBVER:-0.1.5-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

bash -n "$SRC/ammonite-install"
bash -n "$SRC/setup-efi-uki.sh"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN"   "$ROOT/usr/sbin"   "$ROOT/usr/share/ammonite-install"   "$ROOT/usr/share/pixmaps"   "$ROOT/usr/share/applications"   "$ROOT/usr/share/doc/$PKG"   "$ROOT/etc/skel/Desktop"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$SRC/ammonite-install" "$ROOT/usr/sbin/ammonite-install"
install -m 644 "$SRC/setup-efi-uki.sh" "$ROOT/usr/share/ammonite-install/setup-efi-uki.sh"
install -m 644 "$SRC/ammonite-installer.png" "$ROOT/usr/share/pixmaps/ammonite-installer.png"
install -m 644 "$SRC/ammonite-install.desktop" "$ROOT/usr/share/applications/ammonite-install.desktop"
install -m 755 "$SRC/ammonite-install.desktop" "$ROOT/etc/skel/Desktop/Install Ammonite OS.desktop"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Optional rpool special vdev on a second disk (--special-vdev), with
    special_small_blocks=32K like Tower5810, and a non-redundancy warning.
  * Disk picker shows model, serial, size, transport, HDD/SSD and SMART health,
    and never preselects a disk.
  * SMART check warns and requires explicit confirmation before installing onto
    a disk that fails SMART (overall FAILED, or reallocated, pending or
    offline-uncorrectable sectors), including the special vdev disk
    (webaugur/ammonite#75).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )
SIZE="$(du -ks "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END{print s}')"

cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: zfsutils-linux, dosfstools, gdisk, efibootmgr, systemd-ukify, systemd-boot-efi, rsync, debootstrap, smartmontools
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Ammonite OS Live ISO ZFS-root installer
 Whole-disk ZFS-root installer for Ammonite OS Live media, setting up ZFS
 pools, boot environments, Time Slider, zram, and direct-EFI UKI boot.
 Intended for Live ISO images rather than installed systems.
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}"   dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
