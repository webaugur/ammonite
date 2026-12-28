#!/usr/bin/env bash
# Build ammonite-brave: official Brave APT repository and on-demand launcher.
# Does not contain or automatically install the Brave browser.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/brave"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-brave
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

( cd "$SRC" && sha256sum -c SHA256SUMS )
rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/bin" "$ROOT/usr/libexec" \
  "$ROOT/usr/share/ammonite-brave" "$ROOT/usr/share/applications" \
  "$ROOT/etc/skel/Desktop" "$ROOT/etc/xdg/autostart" \
  "$ROOT/usr/lib/systemd/user/graphical-session.target.wants" \
  "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$SRC/ammonite-brave" "$ROOT/usr/bin/ammonite-brave"
install -m 755 "$SRC/ammonite-brave-system" "$ROOT/usr/libexec/ammonite-brave-system"
install -m 644 "$SRC/brave-browser-archive-keyring.gpg" \
  "$SRC/brave-browser-release.sources" "$SRC/web-browser.svg" \
  "$ROOT/usr/share/ammonite-brave/"
install -m 644 "$SRC/ammonite-brave.desktop" "$ROOT/usr/share/applications/ammonite-brave.desktop"
install -m 755 "$SRC/ammonite-brave.desktop" "$ROOT/etc/skel/Desktop/Brave.desktop"
install -m 644 "$SRC/ammonite-brave-sync.desktop" "$ROOT/etc/xdg/autostart/ammonite-brave-sync.desktop"
install -m 644 "$SRC/ammonite-brave-sync.path" "$SRC/ammonite-brave-sync.service" "$ROOT/usr/lib/systemd/user/"
ln -s ../ammonite-brave-sync.path "$ROOT/usr/lib/systemd/user/graphical-session.target.wants/ammonite-brave-sync.path"

cat > "$ROOT/DEBIAN/triggers" <<'EOF'
interest-noawait /usr/share/applications/brave-browser.desktop
EOF
cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
case "$1" in
  configure) /usr/libexec/ammonite-brave-system configure ;;
  triggered) /usr/libexec/ammonite-brave-system sync ;;
esac
exit 0
EOF
cat > "$ROOT/DEBIAN/prerm" <<'EOF'
#!/bin/sh
set -e
case "$1" in
  remove|deconfigure) /usr/libexec/ammonite-brave-system remove ;;
esac
exit 0
EOF
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/prerm"
sh -n "$ROOT/DEBIAN/postinst"
sh -n "$ROOT/DEBIAN/prerm"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Initial release: configure Brave's official signed APT repository and
    provide a desktop and dash launcher that installs Brave only on demand.
    Make Brave the system default browser after installation.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"
find "$ROOT/usr" "$ROOT/etc" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )
SIZE="$(du -ks "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END{print s}')"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: ammonite-apt-proxy (>= 0.1.1-1), apt, ca-certificates, pkexec | policykit-1, python3, python3-gi, gir1.2-gtk-3.0, dpkg (>= 1.17.21)
Section: web
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: On-demand Brave browser installer for Ammonite
 Configures Brave's official signed APT repository without installing or
 redistributing the browser. The launcher installs Brave when requested.
EOF
mkdir -p "$OUT"
DEB="$OUT/$PKG"_"$DEBVER"_all.deb
SOURCE_DATE_EPOCH="$(git -C "$REPO" log -1 --format=%ct)" \
 dpkg-deb --root-owner-group --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
