#!/usr/bin/env bash
# Build ammonite-gdm-theme (Architecture: all): Wild Potato Clan GDM login screen.
# - A copy of Yaru's gnome-shell theme gresource whose gdm.css gets the clan wallpaper as
#   #lockDialogGroup background (verified: gdm.css has "#lockDialogGroup { background-color: #222222; }"),
#   installed as an update-alternatives candidate for gdm-theme.gresource at priority 20 (Yaru is 15).
# - /usr/share/gdm/dconf/95-ammonite (compiled by gdm3 generate-config): dark scheme, Noto Sans 13, green accent; postinst runs /usr/share/gdm/generate-config.
# Usage: packaging/build-ammonite-gdm-theme.sh [outdir]   (default: packaging/out)
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-gdm-theme
DEBVER="${AMMONITE_DEBVER:-0.1.1-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"
WORK="${TMPDIR:-/tmp}/$PKG-work"
BASE=/usr/share/gnome-shell/theme/Yaru/gnome-shell-theme.gresource
WALL="${AMMONITE_GDM_WALLPAPER:-$HOME/Documents/Grok_Automation/ammonite-splash/assets/wildpotato-dark.jpg}"
DEST=/usr/share/gnome-shell/theme/Ammonite
rm -rf "$ROOT" "$WORK"
mkdir -p "$ROOT/usr/share/gdm/dconf" "$WORK/res" "$ROOT/DEBIAN" "$ROOT$DEST" "$ROOT/usr/share/doc/$PKG"
for p in $(gresource list "$BASE"); do
  mkdir -p "$WORK/res$(dirname "$p")"; gresource extract "$BASE" "$p" > "$WORK/res$p"
done
python3 - "$WALL" "$WORK/res/org/gnome/shell/theme/ammonite-wildpotato.jpg" <<'PY'
import sys
from PIL import Image
im=Image.open(sys.argv[1]).convert("RGB"); im.thumbnail((1920,1080),Image.LANCZOS); im.save(sys.argv[2],quality=85,optimize=True)
PY
cat >> "$WORK/res/org/gnome/shell/theme/gdm.css" <<'CSS'

/* ammonite-gdm-theme: Wild Potato Clan */
#lockDialogGroup {
  background-color: #0d1410;
  background-image: url("resource:///org/gnome/shell/theme/ammonite-wildpotato.jpg");
  background-size: cover;
  background-position: center; }
CSS
{ echo '<?xml version="1.0" encoding="UTF-8"?><gresources><gresource prefix="/">'
  ( cd "$WORK/res" && find org -type f | sort | sed 's|.*|<file>&</file>|' )
  echo '</gresource></gresources>'; } > "$WORK/theme.gresource.xml"
glib-compile-resources --sourcedir="$WORK/res" --target="$ROOT$DEST/gnome-shell-theme.gresource" "$WORK/theme.gresource.xml"
cat > "$ROOT/usr/share/gdm/dconf/95-ammonite" <<'EOF'
[org/gnome/desktop/interface]
color-scheme='prefer-dark'
accent-color='green'
font-name='Noto Sans 13'

[org/gnome/login-screen]
logo=''
EOF
cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Wild Potato Clan wallpaper behind the GDM login screen, dark scheme, green accent, Noto Sans; no Ubuntu logo.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  update-alternatives --install /usr/share/gnome-shell/gdm-theme.gresource gdm-theme.gresource \
    /usr/share/gnome-shell/theme/Ammonite/gnome-shell-theme.gresource 20
  [ -x /usr/share/gdm/generate-config ] && /usr/share/gdm/generate-config || true
fi
exit 0
EOF
cat > "$ROOT/DEBIAN/prerm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "deconfigure" ]; then
  update-alternatives --remove gdm-theme.gresource /usr/share/gnome-shell/theme/Ammonite/gnome-shell-theme.gresource || true
fi
exit 0
EOF
cat > "$ROOT/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
  [ -x /usr/share/gdm/generate-config ] && /usr/share/gdm/generate-config || true
fi
exit 0
EOF
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/prerm" "$ROOT/DEBIAN/postrm"
find "$ROOT/usr" -type d -exec chmod 755 {} +
find "$ROOT/usr" -type f -exec chmod 644 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )
SIZE="$(du -ks "$ROOT/usr" | awk '{s+=$1} END{print s}')"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: gdm3, yaru-theme-gnome-shell, dconf-cli | libdconf1, ammonite-fonts-noto
Section: gnome
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Wild Potato Clan login screen for Ammonite (GDM)
 Shows the Wild Potato Clan dark wallpaper behind the GDM login screen
 (gnome-shell theme gresource registered as an alternative for
 gdm-theme.gresource) and sets a dark scheme, green accent and Noto Sans
 for the greeter through /usr/share/gdm/dconf. Remove the package to revert.
EOF
mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
