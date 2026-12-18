#!/usr/bin/env bash
# Build ammonite-coredump (Architecture: all): silent, dialog-free local
# coredump collection for Ammonite OS. See webaugur/ammonite issue #38.
#
# Depends on systemd-coredump, which pipes kernel.core_pattern to
# systemd-coredump, stores compressed dumps in /var/lib/systemd/coredump/
# (coredumpctl list / info / gdb), and raises the soft core limit itself
# (/etc/security/limits.d/20-coredump-debian.conf and
# /usr/lib/systemd/{system,user}.conf.d/20-coredump-debian.conf set
# DefaultLimitCORE=infinity), so dumps are saved despite Ubuntu's soft core 0.
#
# Ships:
#   /etc/systemd/coredump.conf.d/10-ammonite-coredump.conf
#     Storage=external Compress=yes ProcessSizeMax=2G ExternalSizeMax=2G
#     MaxUse=2G KeepFree=5G
# No apport / apport-gtk dependency, no Conflicts: no crash dialogs.
# postinst: daemon-reload, start systemd-coredump.socket, apply
#   /usr/lib/sysctl.d/50-coredump.conf (all || true). postrm: daemon-reload.
#
# Usage: packaging/build-ammonite-coredump.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/coredump"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-coredump
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/share/doc/$PKG" \
  "$ROOT/etc/systemd/coredump.conf.d"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 644 "$SRC/10-ammonite-coredump.conf" \
  "$ROOT/etc/systemd/coredump.conf.d/10-ammonite-coredump.conf"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Initial release: silent, dialog-free local coredump collection via
    systemd-coredump, with bounded storage in /var/lib/systemd/coredump/
    (webaugur/ammonite#38).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  if [ -d /run/systemd/system ]; then
    systemctl daemon-reload || true
    systemctl start systemd-coredump.socket || true
    if [ -x /usr/lib/systemd/systemd-sysctl ] && [ -e /usr/lib/sysctl.d/50-coredump.conf ]; then
      /usr/lib/systemd/systemd-sysctl /usr/lib/sysctl.d/50-coredump.conf || true
    fi
  fi
  echo "ammonite-coredump: crash dumps are saved to /var/lib/systemd/coredump/ (see: coredumpctl list)."
  echo "ammonite-coredump: already-running sessions keep the old core limit; log out and back in once."
fi
exit 0
EOS

cat > "$ROOT/DEBIAN/postrm" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
  if [ -d /run/systemd/system ]; then
    systemctl daemon-reload || true
  fi
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"

find "$ROOT/usr" "$ROOT/etc" -type d -exec chmod 755 {} +
find "$ROOT/usr" "$ROOT/etc" -type f -exec chmod 644 {} +
( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END{print s}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: systemd-coredump
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Silent, dialog-free local coredump collection for Ammonite
 Installs systemd-coredump and configures it so that crashed programs leave
 a compressed core dump in /var/lib/systemd/coredump/, which can be listed
 and analyzed later with "coredumpctl list", "coredumpctl info" and
 "coredumpctl gdb". Nothing is uploaded and no crash dialog or question is
 shown; apport is not installed or required.
 .
 Storage is bounded: dumps up to 2G each, at most 2G of dumps in total, and
 at least 5G of free disk space is kept. Log out and back in once after
 installing so running sessions pick up the raised core size limit.
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
