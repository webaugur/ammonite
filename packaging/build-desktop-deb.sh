#!/usr/bin/env bash
# Build the optional ammonite-desktop .deb (Architecture: all): the
# ammonite-desktop@webaugur.com GNOME Shell 50 extension that pins
# "ammonite-shell --desktop" to the desktop layer (an alternative to DING).
# Usage: packaging/build-desktop-deb.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-desktop
UPSTREAM=0.4.8
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
# --desktop / --close-desktop were added in ammonite-shell 0.4.0-1; the
# transporter beam-in this package turns on at login was ported from the boot
# preview in ammonite-shell 0.4.11-1.
MINSHELL="${AMMONITE_MIN_SHELL:-0.4.11-1}"
UUID=ammonite-desktop@webaugur.com
SRC="$REPO/extensions/$UUID"
ROOT="${TMPDIR:-/tmp}/ammonite-desktop-root"
EXTDIR=/usr/share/gnome-shell/extensions/$UUID

for f in metadata.json extension.js; do
  [ -f "$SRC/$f" ] || { echo "ERROR: missing $SRC/$f" >&2; exit 1; }
done
python3 -m json.tool "$SRC/metadata.json" >/dev/null
if command -v node >/dev/null; then node --check "$SRC/extension.js"; fi

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT$EXTDIR" "$ROOT/usr/share/doc/$PKG"
install -m 644 "$SRC/metadata.json" "$SRC/extension.js" "$ROOT$EXTDIR/"

cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
  echo "ammonite-desktop: DING is left enabled. To switch each user's desktop to Ammonite, run (as that user):"
  echo "  gnome-extensions disable ding@rastersoft.com && gnome-extensions enable ammonite-desktop@webaugur.com"
fi
exit 0
EOF
chmod 755 "$ROOT" "$ROOT/DEBIAN" "$ROOT/DEBIAN/postinst"
sh -n "$ROOT/DEBIAN/postinst"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Desktop never waits on xdg-desktop-portal: ammonite-shell --desktop is
    launched with GDK_DEBUG=no-portals and ADW_DISABLE_PORTAL=1. GTK 4.22 and
    libadwaita 1.9 make blocking portal calls (Settings, host Registry) while
    starting, each with a 25 s D-Bus timeout, so a hung portal left the login
    desktop undrawn.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.6-1) stable; urgency=medium

  * Login beam-in: the desktop icons now beam in with the transporter from
    the Ammonite boot preview video (top-to-bottom scan band with a glowing
    cyan-to-gold edge and sideways shimmer, translucent cyan column, rising
    cyan/gold sparkles, a brief white flash, captions fading in last), one
    icon every 0.18 s, instead of the old fade-in inside a glow column. The
    effect and its quiet shimmer sound live in ammonite-shell 0.4.11-1, which
    this version now requires; the 200 ms login fade this extension installs
    is unchanged. The beam is skipped when GNOME animations are off.
  * Keeps the 0.4.5-1 uniform Overview zoom of the desktop clone.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.5-1) stable; urgency=medium

  * Overview zoom: the desktop clone inside each WorkspaceBackground is no
    longer expanded to fill the zoomed work-area box (which stretched the
    desktop window actor to the box on both axes independently and misplaced
    it when the actor was not exactly the work area). It now keeps the
    actor's size and is scaled uniformly (scale_x == scale_y) from the work
    area origin, so icons keep their proportions during the workspace zoom
    and line up pixel for pixel with the live desktop at overview progress 0.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.4-1) stable; urgency=medium

  * Login animation: during GNOME Shell startup, replace GNOME Shell's login
    zoom (the whole screen growing out of the middle from 75%) with a 200 ms
    fade, so the desktop icons can beam in with Ammonite's Star Trek TNG
    style transporter effect and sound (ammonite-shell 0.4.4). Controlled by
    com.webaugur.ammonite.preferences desktop-skip-shell-startup-animation.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.2-1) stable; urgency=medium

  * Keep the desktop icons visible in the overview: a non-reactive
    Clutter.Clone of the desktop window is added to every WorkspaceBackground
    (scales with the wallpaper) and WorkspaceThumbnail on the desktop's
    monitor, so icons no longer vanish when the overview opens and pop back
    in when it closes. The desktop is still not a window card, in Alt+Tab or
    in the dock.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.0-1) stable; urgency=medium

  * New optional addon: ammonite-desktop@webaugur.com GNOME Shell 50
    extension. Launches ammonite-shell --desktop as a trusted Wayland client
    and pins its ~/Desktop window below all windows, on all workspaces,
    fitted to the primary monitor work area and hidden from Alt+Tab, the dock
    and the overview. Does not disable DING.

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
Depends: ammonite-shell (>= $MINSHELL), gnome-shell (>= 50)
Enhances: ammonite-shell
Section: utils
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Ammonite spatial desktop for GNOME Shell (alternative to DING)
 Optional addon for ammonite-shell. Ships the ammonite-desktop@webaugur.com
 GNOME Shell extension, which runs "ammonite-shell --desktop" and pins its
 transparent ~/Desktop window to the desktop layer, so the desktop gets the
 same freeform icon canvas, Clean Up commands and menus as Ammonite folder
 windows. DING is not disabled automatically; switch with gnome-extensions.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
