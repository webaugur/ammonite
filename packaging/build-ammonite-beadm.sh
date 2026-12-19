#!/usr/bin/env bash
# Build ammonite-beadm (Architecture: all): ZFS boot environment manager
# (beadm), 90indiana-be dracut module, and automatic apt pre-invoke snapshot hook.
# See webaugur/ammonite#46.
# Usage: packaging/build-ammonite-beadm.sh [outdir]
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/beadm"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-beadm
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

bash -n "$SRC/beadm"
bash -n "$SRC/dracut/90indiana-be/module-setup.sh"
sh -n "$SRC/dracut/90indiana-be/indiana-be-pivot.sh"
sh -n "$SRC/indiana-be-apt-snapshot"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN"   "$ROOT/usr/sbin"   "$ROOT/usr/lib/dracut/modules.d/90indiana-be"   "$ROOT/usr/share/doc/$PKG"   "$ROOT/etc/apt/apt.conf.d"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$SRC/beadm" "$ROOT/usr/sbin/beadm"
install -m 755 "$SRC/indiana-be-apt-snapshot" "$ROOT/usr/sbin/indiana-be-apt-snapshot"
install -m 755 "$SRC/dracut/90indiana-be/module-setup.sh"   "$ROOT/usr/lib/dracut/modules.d/90indiana-be/module-setup.sh"
install -m 755 "$SRC/dracut/90indiana-be/indiana-be-pivot.sh"   "$ROOT/usr/lib/dracut/modules.d/90indiana-be/indiana-be-pivot.sh"
install -m 644 "$SRC/80indiana-be-snapshot" "$ROOT/etc/apt/apt.conf.d/80indiana-be-snapshot"

cat > "$ROOT/DEBIAN/conffiles" <<'EOC'
/etc/apt/apt.conf.d/80indiana-be-snapshot
EOC

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Initial Debian package: ships /usr/sbin/beadm, 90indiana-be dracut
    module, /usr/sbin/indiana-be-apt-snapshot, and apt pre-invoke hook
    (webaugur/ammonite#46).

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
Depends: zfsutils-linux
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: ZFS boot environment manager (beadm) and dracut pivot module
 OpenSolaris-inspired boot environment management for ZFS root systems on
 Ammonite OS. Ships /usr/sbin/beadm, the 90indiana-be dracut boot-pivot
 module, and an apt pre-invoke snapshot hook that no-ops safely when / is
 not on ZFS.
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}"   dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
