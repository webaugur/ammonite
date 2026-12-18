#!/usr/bin/env bash
# Build the ammonite-shell-all metapackage .deb (Architecture: all).
#
# Pure metapackage: ships no files except /usr/share/doc, no dconf/gschema
# overrides, and never touches user settings. It only Depends on everything
# Ammonite needs for all of its features to work:
#   ammonite-shell, ammonite-desktop, a Nautilus replacement (purge or replace),
#   ammonite-recent-nanny, ammonite-chrome, the top-menubar / apps-menu /
#   places-menu GNOME Shell extensions, zfsutils-linux (ZFS properties),
#   PipeWire (pw-play: transporter beam sound), GVfs (folder backgrounds,
#   emblems, icon positions, mounts), glycin thumbnailers, ptyxis,
#   gnome-text-editor, loupe and gnome-disk-utility.
#
# The first alternative of the Nautilus replacement is ammonite-purge-nautilus,
# so clean installs get no Nautilus and no localsearch; systems that already
# have ammonite-replace-nautilus (or purge) are satisfied as they are.
#
# Usage: packaging/build-ammonite-shell-all.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-shell-all
UPSTREAM=0.4.5
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

DEPENDS=(
  "ammonite-shell (>= 0.4.4-1)"
  "ammonite-desktop (>= 0.4.4-1)"
  "ammonite-purge-nautilus (>= 0.4.1-1) | ammonite-replace-nautilus (>= 0.4.1-1)"
  "ammonite-recent-nanny (>= 0.4.1-1)"
  "ammonite-chrome (>= 0.1.0-1)"
  "gnome-shell-extension-top-menubar"
  "gnome-shell-extension-apps-menu"
  "gnome-shell-extension-places-menu"
  "zfsutils-linux"
  "pipewire-bin"
  "pipewire-audio"
  "gvfs"
  "gvfs-daemons"
  "gvfs-backends"
  "gvfs-fuse"
  "glycin-thumbnailers"
  "ptyxis"
  "gnome-text-editor"
  "loupe"
  "gnome-disk-utility"
  "ammonite-fonts-noto (>= 0.1.0-1)"
  "locales"
  "language-pack-en"
  "language-pack-fr"
  "language-pack-de"
  "language-pack-gnome-en"
  "language-pack-gnome-fr"
  "language-pack-gnome-de"
  "ibus-m17n"
  "m17n-db"
  "xkb-data"
  "fonts-noto-core"
  "fonts-noto-mono"
  "fonts-noto-ui-core"
  "fonts-noto-color-emoji"
  "fonts-noto-cjk"
)
DEPENDS_LINE="$(printf '%s\n' "${DEPENDS[@]}" | paste -sd, - | sed 's/,/, /g')"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Also require ammonite-fonts-noto (Noto default fonts; US English,
    Canadian French, German and Cherokee input sources and locales),
    locales, the English, French and German language packs, ibus-m17n,
    m17n-db, xkb-data and the Noto font packages.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

find "$ROOT/usr" -type d -exec chmod 755 {} +
find "$ROOT/usr" -type f -exec chmod 644 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | cut -f1)"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: $DEPENDS_LINE
Section: metapackages
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Ammonite with everything needed for all features
 Metapackage for the Ammonite spatial file manager: ammonite-shell, the
 ammonite-desktop extension, a Nautilus replacement (ammonite-purge-nautilus
 by default), ammonite-recent-nanny, ammonite-chrome, the top-menubar,
 apps-menu and places-menu GNOME Shell extensions, ZFS tools, PipeWire
 (pw-play for the transporter sound), GVfs, glycin thumbnailers, Ptyxis,
 GNOME Text Editor, Loupe and GNOME Disk Utility.
 .
 It also requires ammonite-fonts-noto (Noto as the default font for all
 languages; US English, Canadian French, German and Cherokee as default
 input sources and locales), the English, French and German language packs,
 ibus-m17n, m17n-db, xkb-data and the Noto font packages.
 .
 This package contains no files and changes no settings.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
