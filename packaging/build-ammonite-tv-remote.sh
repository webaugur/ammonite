#!/usr/bin/env bash
# Build ammonite-tv-remote (Architecture: all): GNOME Shell top-panel remote
# for a Samsung Tizen TV over IP (ammonite-tv-remote@webaugur.com), with a
# compact TV volume slider beside the TV icon.
#
# Ships:
#   /usr/share/gnome-shell/extensions/ammonite-tv-remote@webaugur.com/
#       {metadata.json,extension.js,prefs.js,tvClient.js,stylesheet.css,schemas/}
#   /usr/share/glib-2.0/schemas/org.gnome.shell.extensions.ammonite-tv-remote.gschema.xml
# postinst/postrm only run glib-compile-schemas; they never touch dconf or
# enable the extension for anyone.
#
# Usage: packaging/build-ammonite-tv-remote.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/tv-remote"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-tv-remote
DEBVER="${AMMONITE_DEBVER:-0.1.2-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"
EXT=ammonite-tv-remote@webaugur.com
SCHEMA=org.gnome.shell.extensions.ammonite-tv-remote.gschema.xml
EXTDIR="$ROOT/usr/share/gnome-shell/extensions/$EXT"

for f in extension.js prefs.js tvClient.js; do
  node --check "$SRC/$f"
done
glib-compile-schemas --strict --dry-run "$SRC/schemas"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/share/doc/$PKG" \
  "$EXTDIR/schemas" \
  "$ROOT/usr/share/glib-2.0/schemas"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

for f in metadata.json extension.js prefs.js tvClient.js stylesheet.css; do
  install -m 644 "$SRC/$f" "$EXTDIR/$f"
done
install -m 644 "$SRC/schemas/$SCHEMA" "$EXTDIR/schemas/$SCHEMA"
install -m 644 "$SRC/schemas/$SCHEMA" "$ROOT/usr/share/glib-2.0/schemas/$SCHEMA"
glib-compile-schemas --strict "$EXTDIR/schemas"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Put the TV icon and the compact TV volume slider inside ONE panel button
    (one status-area widget). They were two separate status-area widgets both
    added at index 1, so ubuntu-appindicators inserted icons such as Grok Bot
    between them (#55). Clicking the TV icon toggles the remote menu; dragging
    or scrolling the slider changes TV volume without opening the menu (presses
    on the slider disable the button click gesture in the capture phase). The
    "Show volume slider in the panel" preference hides only the slider. The
    combined button drops one set of button paddings, so it is narrower than
    the two separate widgets.

  * Rename the extension UUID from samsung-tv-remote@webaugur.com to
    ammonite-tv-remote@webaugur.com and the GSettings schema from
    org.gnome.shell.extensions.samsung-tv-remote to
    org.gnome.shell.extensions.ammonite-tv-remote, so the UUID matches the
    package name. Enable with: gnome-extensions enable
    ammonite-tv-remote@webaugur.com

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.1.0-1) stable; urgency=medium

  * Initial release: top-panel Samsung TV remote (video-display icon) with a
    compact horizontal TV volume slider beside the icon, menu volume slider
    with mute and readout, power, Wake-on-LAN, source/HDMI inputs, D-pad,
    channel and media keys, app launcher (YouTube, Prime Video, Disney+,
    Clocky), pairing shared with the samsungtv CLI token file, and a
    Libadwaita preferences dialog.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  if command -v glib-compile-schemas >/dev/null 2>&1; then
    glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || true
  fi
  echo "ammonite-tv-remote: installed. Enable the top-panel remote with:"
  echo "  gnome-extensions enable ammonite-tv-remote@webaugur.com"
  echo "(on Wayland, log out and back in first if the extension is not listed yet)"
fi
exit 0
EOS
cat > "$ROOT/DEBIAN/postrm" <<'EOS'
#!/bin/sh
set -e
if command -v glib-compile-schemas >/dev/null 2>&1; then
  glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || true
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"
sh -n "$ROOT/DEBIAN/postinst"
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
Depends: gnome-shell (>= 48), libglib2.0-bin, gir1.2-soup-3.0, libadwaita-1-0
Section: gnome
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Samsung TV IP remote for the Ammonite top panel
 Adds a TV remote to the GNOME Shell top panel
 (ammonite-tv-remote@webaugur.com) for a Samsung Tizen TV on the LAN, such as
 the Samsung UN32M4500. A compact horizontal volume slider sits beside the
 TV icon; the drop-down menu shows TV name and online/standby status, volume
 slider with mute, power, Wake-on-LAN, source and HDMI inputs, D-pad,
 channel and media keys, and launchers for YouTube, Prime Video, Disney+
 and Clocky.
 .
 Keys use the secure WebSocket remote (port 8002) with the pairing token
 shared with the samsungtv CLI (~/.config/indianadell/samsungtv.token);
 volume and mute use UPnP (port 9197); status and app launch use REST
 (port 8001).
EOC

mkdir -p "$OUT"
dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$OUT/${PKG}_${DEBVER}_all.deb" >/dev/null
echo "$OUT/${PKG}_${DEBVER}_all.deb"
