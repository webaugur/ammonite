#!/usr/bin/env bash
# Build ammonite-time-slider (Architecture: all): ZFS Time Slider GUI,
# launcher, Files Scripts menu entry, and snapshot template configuration.
# See webaugur/ammonite#46.
# Usage: packaging/build-ammonite-time-slider.sh [outdir]
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/time-slider"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-time-slider
DEBVER="${AMMONITE_DEBVER:-0.1.2-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

python3 -m py_compile "$SRC/ammonite-time-slider"
sh -n "$SRC/nautilus-script-time-slider"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN"   "$ROOT/usr/bin"   "$ROOT/usr/share/applications"   "$ROOT/usr/share/doc/$PKG"   "$ROOT/etc/skel/.local/share/nautilus/scripts"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$SRC/ammonite-time-slider" "$ROOT/usr/bin/ammonite-time-slider"
install -m 644 "$SRC/com.webaugur.Ammonite.TimeSlider.desktop"   "$ROOT/usr/share/applications/com.webaugur.Ammonite.TimeSlider.desktop"
install -m 755 "$SRC/nautilus-script-time-slider"   "$ROOT/etc/skel/.local/share/nautilus/scripts/Time Slider"
cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  if command -v systemctl >/dev/null 2>&1; then
    for d in /etc/systemd/system /usr/lib/systemd/system /lib/systemd/system; do
      if [ -e "$d/ammonite-snapshot.timer" ]; then
        systemctl enable ammonite-snapshot.timer >/dev/null 2>&1 || true
        break
      fi
    done
  fi
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst"
sh -n "$ROOT/DEBIAN/postinst"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG (0.1.2-1) stable; urgency=medium

  * Drop the legacy /etc/sanoid/sanoid.conf conffile left over from 0.1.0-1.
    Nothing under /etc/sanoid is shipped or created. No rm_conffile: a leftover
    /etc/sanoid/sanoid.conf is still read by ammonite-snapshot as a fallback
    when /etc/ammonite/snapshot.conf lists no datasets, so it is left for the
    administrator to remove.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.1.1-1) stable; urgency=medium

  * Use ammonite-snapshot instead of sanoid: depend on ammonite-snapshot,
    leave the templates to ammonite-snapshot (/etc/ammonite/snapshot.conf), and enable
    ammonite-snapshot.timer instead of sanoid.timer.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.1.0-1) stable; urgency=medium

  * Initial Debian package: ships /usr/bin/ammonite-time-slider, desktop
    launcher, Files Scripts menu entry, and /etc/sanoid/sanoid.conf
    templates (webaugur/ammonite#46).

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
Depends: ammonite-snapshot, python3, python3-gi, gir1.2-gtk-4.0, gir1.2-adw-1
Section: utils
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: ZFS snapshot Time Slider browser for Ammonite OS
 OpenSolaris-inspired Time Slider GUI for browsing, comparing, and restoring
 earlier versions of files and folders from ZFS snapshots (.zfs/snapshot).
 Ships the desktop launcher and Files right-click Scripts entry. The snapshot templates live in
 ammonite-snapshot (/etc/ammonite/snapshot.conf).
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}"   dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
