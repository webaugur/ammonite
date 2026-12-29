#!/usr/bin/env bash
# Build lan-mouse (Architecture: amd64) from the vendored upstream Lan Mouse
# v0.12.0 source (https://github.com/feschber/lan-mouse, commit 77d6a20),
# unmodified. Mouse and keyboard sharing between computers on the LAN, with
# Wayland support on GNOME >= 45 through libei / the desktop portals.
# David, 2026-12-29: "Lan Mouse definitely. make it required by the desktop
# package." Ubuntu 26.04 has no lan-mouse package (webaugur/ammonite#79).
# Installs the upstream desktop file, icon, systemd user unit and firewalld
# service definition. The user unit is NOT enabled by default: Lan Mouse needs
# per-machine setup (clients and authorized fingerprints).
# Build deps (upstream README, Ubuntu): libadwaita-1-dev libgtk-4-dev
# libx11-dev libxtst-dev, plus cargo/rustc and glib-compile-resources.
# Usage: packaging/build-lan-mouse.sh [outdir]   (default: packaging/out)
# Needs no root and installs nothing.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/lan-mouse/upstream"
OUT="${1:-$HERE/out}"
PKG=lan-mouse
UPVER=0.12.0
DEBVER="${LAN_MOUSE_DEBVER:-$UPVER-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"
RUN_BUILD="${RUN_BUILD:-/home/user/Documents/IndianaDell/bin/run-build}"

grep -q "^version = \"$UPVER\"" "$SRC/Cargo.toml" || { echo "ERROR: vendored source is not $UPVER" >&2; exit 1; }

if [ -x "$RUN_BUILD" ]; then
  "$RUN_BUILD" -- cargo build --manifest-path "$SRC/Cargo.toml" --release --locked
else
  cargo build --manifest-path "$SRC/Cargo.toml" --release --locked
fi

BIN="$SRC/target/release/lan-mouse"
[ -x "$BIN" ] || { echo "ERROR: release binary missing: $BIN" >&2; exit 1; }
desktop-file-validate "$SRC/de.feschber.LanMouse.desktop"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/bin" \
  "$ROOT/usr/share/applications" \
  "$ROOT/usr/share/icons/hicolor/scalable/apps" \
  "$ROOT/usr/lib/systemd/user" \
  "$ROOT/usr/lib/firewalld/services" \
  "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$BIN" "$ROOT/usr/bin/lan-mouse"
strip --strip-unneeded "$ROOT/usr/bin/lan-mouse" 2>/dev/null || true
install -m 644 "$SRC/de.feschber.LanMouse.desktop" "$ROOT/usr/share/applications/de.feschber.LanMouse.desktop"
install -m 644 "$SRC/lan-mouse-gtk/resources/de.feschber.LanMouse.svg" "$ROOT/usr/share/icons/hicolor/scalable/apps/de.feschber.LanMouse.svg"
install -m 644 "$SRC/service/lan-mouse.service" "$ROOT/usr/lib/systemd/user/lan-mouse.service"
install -m 644 "$SRC/firewall/lan-mouse.xml" "$ROOT/usr/lib/firewalld/services/lan-mouse.xml"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"
install -m 644 "$SRC/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"

cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Package upstream Lan Mouse $UPVER for Ammonite and require it from
    ammonite-desktop (webaugur/ammonite#79). Ubuntu 26.04 ships no lan-mouse
    package. Built from the unmodified upstream v0.12.0 source with the
    default features (GTK frontend, libei, remote-desktop portal, wlroots and
    X11 backends). Ships the upstream desktop entry, icon, systemd user unit
    (not enabled by default) and firewalld service file (UDP 4242).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

SHLIBS=""
TMPD="$(mktemp -d)"
mkdir -p "$TMPD/debian"
cat > "$TMPD/debian/control" <<CTRL
Source: $PKG
Section: gnome
Priority: optional
Maintainer: David L Norris <dave@webaugur.com>

Package: $PKG
Architecture: amd64
Description: placeholder
CTRL
if ( cd "$TMPD" && dpkg-shlibdeps -O "$ROOT/usr/bin/lan-mouse" > "$TMPD/substvars" 2> "$TMPD/err" ); then
  SHLIBS="$(sed -n 's/^shlibs:Depends=//p' "$TMPD/substvars")"
else
  cat "$TMPD/err" >&2
fi
rm -rf "$TMPD"
[ -n "$SHLIBS" ] || { echo "ERROR: dpkg-shlibdeps produced no Depends" >&2; exit 1; }

find "$ROOT/usr" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | cut -f1)"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: amd64
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: $SHLIBS
Section: gnome
Priority: optional
Homepage: https://github.com/feschber/lan-mouse
Description: Mouse and keyboard sharing between computers on the LAN
 Lan Mouse is a software KVM switch: it shares one mouse and keyboard with
 other computers on the local network. It supports Wayland on GNOME 45 and
 later and KDE Plasma 6.1 and later (through libei and the desktop portals),
 wlroots compositors, and X11 on the receiving end. Traffic is encrypted with
 DTLS, and remote machines must be authorized by certificate fingerprint.
 .
 Listens on UDP port 4242 by default. Includes a GTK4/libadwaita window, a
 command-line daemon mode (lan-mouse daemon) and a systemd user unit.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_amd64.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$HERE" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
