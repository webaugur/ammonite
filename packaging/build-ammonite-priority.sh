#!/usr/bin/env bash
# Build ammonite-priority (Architecture: all): systemd cgroup v2 priority
# tiering for Ammonite OS (webaugur/ammonite#37).
#
# Ships:
#   /usr/lib/systemd/system/user-.slice.d/20-ammonite-priority.conf
#   /usr/lib/systemd/system/user@.service.d/20-ammonite-priority.conf
#   /usr/lib/systemd/user/session.slice.d/20-ammonite-priority.conf
#   /usr/lib/systemd/user/app.slice.d/20-ammonite-priority.conf
#   /usr/lib/systemd/user/background.slice.d/20-ammonite-priority.conf
#   /usr/lib/systemd/user/ammonite-io.slice
#   /usr/lib/systemd/user/org.gnome.Shell@.service.d/20-ammonite-priority.conf
#   /usr/lib/systemd/user/ammonite-menubar-daemon.service.d/20-ammonite-priority.conf
#   /usr/lib/systemd/user/ammonite-soundd.service.d/20-ammonite-priority.conf
#   /usr/share/doc/ammonite-priority/README.md
#
# Usage: packaging/build-ammonite-priority.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/priority"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-priority
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/share/doc/$PKG" \
  "$ROOT/usr/lib/systemd/system/user-.slice.d" \
  "$ROOT/usr/lib/systemd/system/user@.service.d" \
  "$ROOT/usr/lib/systemd/user/session.slice.d" \
  "$ROOT/usr/lib/systemd/user/app.slice.d" \
  "$ROOT/usr/lib/systemd/user/background.slice.d" \
  "$ROOT/usr/lib/systemd/user/org.gnome.Shell@.service.d" \
  "$ROOT/usr/lib/systemd/user/ammonite-menubar-daemon.service.d" \
  "$ROOT/usr/lib/systemd/user/ammonite-soundd.service.d"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 644 "$SRC/system/user-.slice.d/20-ammonite-priority.conf" \
  "$ROOT/usr/lib/systemd/system/user-.slice.d/20-ammonite-priority.conf"
install -m 644 "$SRC/system/user@.service.d/20-ammonite-priority.conf" \
  "$ROOT/usr/lib/systemd/system/user@.service.d/20-ammonite-priority.conf"
install -m 644 "$SRC/user/session.slice.d/20-ammonite-priority.conf" \
  "$ROOT/usr/lib/systemd/user/session.slice.d/20-ammonite-priority.conf"
install -m 644 "$SRC/user/app.slice.d/20-ammonite-priority.conf" \
  "$ROOT/usr/lib/systemd/user/app.slice.d/20-ammonite-priority.conf"
install -m 644 "$SRC/user/background.slice.d/20-ammonite-priority.conf" \
  "$ROOT/usr/lib/systemd/user/background.slice.d/20-ammonite-priority.conf"
install -m 644 "$SRC/user/ammonite-io.slice" \
  "$ROOT/usr/lib/systemd/user/ammonite-io.slice"
install -m 644 "$SRC/user/org.gnome.Shell@.service.d/20-ammonite-priority.conf" \
  "$ROOT/usr/lib/systemd/user/org.gnome.Shell@.service.d/20-ammonite-priority.conf"
install -m 644 "$SRC/user/ammonite-menubar-daemon.service.d/20-ammonite-priority.conf" \
  "$ROOT/usr/lib/systemd/user/ammonite-menubar-daemon.service.d/20-ammonite-priority.conf"
install -m 644 "$SRC/user/ammonite-soundd.service.d/20-ammonite-priority.conf" \
  "$ROOT/usr/lib/systemd/user/ammonite-soundd.service.d/20-ammonite-priority.conf"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Initial release (webaugur/ammonite#37): delegate io and cpuset to
    user@.service, enable CPU/IO accounting on user-.slice, and configure
    cgroup v2 CPUWeight/IOWeight/MemoryLow tiers across session.slice (500),
    ammonite-io.slice (IOWeight=250), app.slice (100), and background.slice
    (20). Places ammonite-menubar-daemon and ammonite-soundd in session.slice.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ] && [ -d /run/systemd/system ]; then
  systemctl daemon-reload >/dev/null 2>&1 || true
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

find "$ROOT/usr" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | awk '{print $1}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: systemd (>= 252)
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Cgroup v2 priority tiering for the Ammonite desktop shell
 Configures systemd cgroup v2 CPU, I/O, and soft memory-reclaim tiers so the
 desktop compositor, input, audio, and core interactive session services stay
 responsive under heavy background CPU or disk load:
 .
  * Delegates cpu, cpuset, io, memory, and pids to user@.service.
  * Tier 1 (session.slice + org.gnome.Shell@.service): CPUWeight=500,
    IOWeight=500, MemoryLow=512M/256M; moves ammonite-menubar-daemon and
    ammonite-soundd into session.slice.
  * Tier 2 (ammonite-io.slice): CPUWeight=100, IOWeight=250 for interactive
    storage/file operations.
  * Normal (app.slice): CPUWeight=100, IOWeight=100.
  * Background (background.slice): CPUWeight=20, IOWeight=20.
 .
 Uses cgroup v2 weights instead of negative Nice= on gnome-shell so child
 applications launched into app.slice scopes never inherit elevated nice.
EOC

mkdir -p "$OUT"
dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$OUT/${PKG}_${DEBVER}_all.deb" >/dev/null
echo "$OUT/${PKG}_${DEBVER}_all.deb"
