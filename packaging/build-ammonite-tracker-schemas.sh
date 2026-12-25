#!/usr/bin/env bash
# Build ammonite-tracker-schemas (Architecture: all): Tracker3 GSettings XML
# schemas for Ammonite systems that exclude localsearch (such as the Live ISO).
# ammonite-shell reads org.freedesktop.Tracker3.Miner.Files at startup and
# aborts if the schema is absent; this package ships only the schema XML
# (no miner daemon, units, or autostart) and Conflicts with localsearch.
# See webaugur/ammonite issue #47.
#
# Usage: packaging/build-ammonite-tracker-schemas.sh [outdir]
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/tracker-schemas"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-tracker-schemas
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/share/glib-2.0/schemas" \
  "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 644 \
  "$SRC/org.freedesktop.Tracker3.Extract.gschema.xml" \
  "$SRC/org.freedesktop.Tracker3.FTS.gschema.xml" \
  "$SRC/org.freedesktop.Tracker3.Miner.Files.gschema.xml" \
  "$ROOT/usr/share/glib-2.0/schemas/"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Initial release: package org.freedesktop.Tracker3.*.gschema.xml schemas
    without the localsearch daemon, replacing manual dpkg-deb extraction in
    the Live ISO build scripts (webaugur/ammonite#47).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ] && command -v glib-compile-schemas >/dev/null 2>&1; then
  glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || true
fi
exit 0
EOS

cat > "$ROOT/DEBIAN/postrm" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
  if command -v glib-compile-schemas >/dev/null 2>&1 && [ -d /usr/share/glib-2.0/schemas ]; then
    glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || true
  fi
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"
sh -n "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"

find "$ROOT/usr" -type d -exec chmod 755 {} +
find "$ROOT/usr" -type f -exec chmod 644 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | awk '{s+=$1} END{print s}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: libglib2.0-bin
Provides: ammonite-tracker3-schemas
Conflicts: localsearch
Section: libs
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Tracker3 GSettings schemas without the localsearch daemon
 Ships only the org.freedesktop.Tracker3.*.gschema.xml GSettings schema files
 required by ammonite-shell when localsearch is excluded (such as on the
 Ammonite Live ISO). Conflicts with localsearch so it cannot be installed
 alongside the full localsearch package.
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
