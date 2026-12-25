#!/usr/bin/env bash
# Build ammonite-verity_<ver>_all.deb (Architecture: all):
# Dracut 95ammonite-verity module + ammonite-verity-verify CLI for fail-closed
# SHA-256 dm-verity verification of the Ammonite Live ISO squashfs (#41).
# Usage: packaging/build-ammonite-verity.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-verity
UPSTREAM=0.1.0
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
SRC="$REPO/packaging/verity"
ROOT="${TMPDIR:-/tmp}/ammonite-verity-root"
MODDIR="/usr/lib/dracut/modules.d/95ammonite-verity"

for f in module-setup.sh parse-ammonite-verity.sh ammonite-verity-genrules.sh          ammonite-verity-live-root.sh ammonite-verity-verify README.md; do
  [ -f "$SRC/$f" ] || { echo "ERROR: missing $SRC/$f" >&2; exit 1; }
done

bash -n "$SRC/module-setup.sh"
sh -n "$SRC/parse-ammonite-verity.sh"       "$SRC/ammonite-verity-genrules.sh"       "$SRC/ammonite-verity-live-root.sh"       "$SRC/ammonite-verity-verify"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT$MODDIR" "$ROOT/usr/sbin" "$ROOT/usr/share/doc/$PKG"

install -m 755 "$SRC/module-setup.sh" "$ROOT$MODDIR/module-setup.sh"
install -m 755 "$SRC/parse-ammonite-verity.sh" "$ROOT$MODDIR/parse-ammonite-verity.sh"
install -m 755 "$SRC/ammonite-verity-genrules.sh" "$ROOT$MODDIR/ammonite-verity-genrules.sh"
install -m 755 "$SRC/ammonite-verity-live-root.sh" "$ROOT$MODDIR/ammonite-verity-live-root.sh"
install -m 755 "$SRC/ammonite-verity-verify" "$ROOT/usr/sbin/ammonite-verity-verify"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"

cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Initial release: port Ammonite Live ISO SHA-256 dm-verity verification
    from initramfs-tools + casper to dracut module 95ammonite-verity
    integrating with 70dmsquash-live, plus offline ammonite-verity-verify
    CLI (webaugur/ammonite#41).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

find "$ROOT/usr" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | cut -f1)"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: dracut-core, cryptsetup-bin, dmsetup, util-linux, coreutils
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Dracut dm-verity verification module for Ammonite Live ISO
 Provides the 95ammonite-verity dracut module and ammonite-verity-verify CLI
 for fail-closed SHA-256 dm-verity verification of the Ammonite Live ISO
 squashfs under dracut + 70dmsquash-live.
 .
 Activates only when live media and verity parameters (or an embedded
 /conf/ammonite-verity.roothash) are present; safe no-op on installed
 ZFS/ext4 systems.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
