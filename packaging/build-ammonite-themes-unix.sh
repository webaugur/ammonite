#!/usr/bin/env bash
# Build the ammonite-themes-unix .deb package (UNIX Thirteen Clans Theme Group).
# Ships wallpapers, icon themes, GTK4 libadwaita palettes, Ptyxis palettes, and
# group.json under /usr/share/ammonite-chrome/clans/unix/, plus /usr/share/icons/,
# /usr/share/backgrounds/ammonite-unix/, and gnome-background-properties symlinks.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/.." && pwd)"
SRC="$HERE/themes-unix"
OUT="$HERE/out"

PKG="ammonite-themes-unix"
UPSTREAM="0.1.0"
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
ARCH="all"
DEB="$OUT/${PKG}_${DEBVER}_${ARCH}.deb"

[ -f "$SRC/palette/group.json" ] || { echo "missing $SRC/palette/group.json" >&2; exit 1; }

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
ROOT="$STAGE/root"
CLAN_DST="$ROOT/usr/share/ammonite-chrome/clans/unix"

install -d -m 755 "$ROOT/DEBIAN" "$CLAN_DST" \
  "$ROOT/usr/share/icons" \
  "$ROOT/usr/share/backgrounds/ammonite-unix" \
  "$ROOT/usr/share/gnome-background-properties" \
  "$ROOT/usr/share/doc/$PKG"

# Copy UNIX Theme Group assets (no previews).
cp -a "$SRC/wallpapers" "$SRC/icons" "$SRC/palette" "$CLAN_DST/"
find "$CLAN_DST" -name 'preview-*.png' -delete
chmod -R u=rwX,go=rX "$CLAN_DST"

# Symlink all 14 Ammonite-UNIX* icon themes into /usr/share/icons/ (zero duplication).
for theme_dir in "$CLAN_DST/icons"/Ammonite-UNIX*; do
  [ -d "$theme_dir" ] || continue
  theme="$(basename "$theme_dir")"
  ln -s "/usr/share/ammonite-chrome/clans/unix/icons/$theme" "$ROOT/usr/share/icons/$theme"
done

# Symlink all 26 light/dark wallpapers into /usr/share/backgrounds/ammonite-unix/
# and register gnome-background-properties XML for GNOME Settings Appearance.
for wp in "$CLAN_DST/wallpapers"/*.jpg; do
  [ -f "$wp" ] || continue
  base="$(basename "$wp")"
  ln -s "/usr/share/ammonite-chrome/clans/unix/wallpapers/$base" "$ROOT/usr/share/backgrounds/ammonite-unix/$base"
done
ln -s "/usr/share/ammonite-chrome/clans/unix/wallpapers/ammonite-unix-wallpapers.xml" \
  "$ROOT/usr/share/gnome-background-properties/ammonite-unix-wallpapers.xml"

# Docs, copyright, and changelog
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"
if [ -f "$REPO/docs/theme-groups.md" ]; then
  install -m 644 "$REPO/docs/theme-groups.md" "$ROOT/usr/share/doc/$PKG/theme-groups.md"
fi

cat > "$ROOT/usr/share/doc/$PKG/copyright" <<'EOF'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: ammonite-themes-unix
Source: https://github.com/webaugur/ammonite

Files: *
Copyright: 2026 David L Norris <dave@webaugur.com>
License: GPL-3+
 This package is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 3 of the License, or
 (at your option) any later version.
EOF

cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Initial release of the Ammonite UNIX Thirteen Clans Theme Group
    (AT&T, Berkeley, Xenix, SunOS, Solaris, SGI IRIX, OS-9, Linux,
    Mac OS X, Plan 9, NeXTSTEP, IBM AIX, HP-UX) with paired 2560x1440
    light/dark vintage computer lab wallpapers, 14 Ammonite-UNIX* icon
    themes, 26 libadwaita GTK4 CSS palettes, 13 Ptyxis terminal palettes,
    and group.json manifest (webaugur/ammonite#48).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n "$ROOT/usr/share/doc/$PKG/changelog.Debian"

SIZE="$(du -sk "$ROOT" | cut -f1)"

cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: $ARCH
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Recommends: ammonite-chrome (>= 0.2.6-1)
Enhances: ammonite-chrome, ammonite-desktop
Section: x11
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Ammonite UNIX Thirteen Clans Theme Group
 Vintage computer lab Theme Group for Ammonite OS featuring 13 UNIX &
 UNIX-like workstation clans: AT&T, Berkeley, Xenix, SunOS, Solaris,
 SGI IRIX, OS-9, Linux, Mac OS X, Plan 9, NeXTSTEP, IBM AIX, and HP-UX.
 .
 Includes paired 2560x1440 light and dark wallpapers, the Ammonite-UNIX
 base icon theme plus 13 per-clan folder icon themes, libadwaita GTK4
 light/dark palettes, Ptyxis terminal palettes, and the group.json
 manifest for ammonite-chrome.
EOF
chmod 644 "$ROOT/DEBIAN/control"
chmod -R go-w "$ROOT"

mkdir -p "$OUT"
rm -f "$DEB"
dpkg-deb --root-owner-group --build "$ROOT" "$DEB" >/dev/null
echo "built $DEB"
dpkg-deb -I "$DEB"
