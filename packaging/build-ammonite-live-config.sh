#!/usr/bin/env bash
# Build ammonite-live-config (Architecture: all): Live-ISO-only session glue
# (gdm3-free Wayland autologin, PAM stack, D-Bus DisplayManager presence,
# desktop launcher trust/activation, lock-warning suppression, Live APT pins,
# and NetworkManager manage-all config).
#
# Do NOT install this package on regular GDM workstations (Conflicts: gdm3).
# See webaugur/ammonite issue #47.
#
# Usage: packaging/build-ammonite-live-config.sh [outdir]
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/live-config"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-live-config
DEBVER="${AMMONITE_DEBVER:-0.2.0-1}"
PMOD="$SRC/97ammonite-persist"
PMODDIR=/usr/lib/dracut/modules.d/97ammonite-persist
ROOT="${TMPDIR:-/tmp}/$PKG-root"

python3 -m py_compile "$SRC/ammonite-dm-presence"
rm -rf "$SRC/__pycache__"
sh -n "$SRC/ammonite-trust-desktop-icons"
bash -n "$PMOD/module-setup.sh"
sh -n "$PMOD/ammonite-persist.sh"
sh -n "$PMOD/ammonite-persist-genrules.sh"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/libexec" \
  "$ROOT/usr/lib/systemd/system" \
  "$ROOT/usr/share/applications" \
  "$ROOT/usr/share/doc/$PKG" \
  "$ROOT/etc/dbus-1/system.d" \
  "$ROOT/etc/pam.d" \
  "$ROOT/etc/systemd/system" \
  "$ROOT/etc/dconf/db/local.d" \
  "$ROOT/etc/xdg/autostart" \
  "$ROOT/etc/skel/.local/share/gnome-shell" \
  "$ROOT/etc/apt/preferences.d" \
  "$ROOT/etc/apt/apt.conf.d" \
  "$ROOT/etc/NetworkManager/conf.d" \
  "$ROOT/etc/sudoers.d"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$SRC/ammonite-dm-presence" "$ROOT/usr/libexec/ammonite-dm-presence"
install -m 644 "$SRC/ammonite-dm-presence.conf" "$ROOT/etc/dbus-1/system.d/ammonite-dm-presence.conf"
install -m 644 "$SRC/ammonite-dm-presence.service" "$ROOT/usr/lib/systemd/system/ammonite-dm-presence.service"

install -m 644 "$SRC/ammonite-autologin.pam" "$ROOT/etc/pam.d/ammonite-autologin"
install -m 644 "$SRC/ammonite-autologin.service" "$ROOT/etc/systemd/system/ammonite-autologin.service"
install -m 644 "$SRC/01-ammonite-nogdm" "$ROOT/etc/dconf/db/local.d/01-ammonite-nogdm"

install -m 644 "$SRC/ammonite-launch-desktop.desktop" "$ROOT/usr/share/applications/ammonite-launch-desktop.desktop"
install -m 755 "$SRC/ammonite-recovery-autostart" "$ROOT/usr/libexec/ammonite-recovery-autostart"
install -m 644 "$SRC/ammonite-recovery-autostart.desktop" "$ROOT/etc/xdg/autostart/ammonite-recovery-autostart.desktop"
install -m 755 "$SRC/ammonite-trust-desktop-icons" "$ROOT/usr/libexec/ammonite-trust-desktop-icons"
install -m 644 "$SRC/ammonite-trust-desktop-icons.desktop" "$ROOT/etc/xdg/autostart/ammonite-trust-desktop-icons.desktop"

: > "$ROOT/etc/skel/.local/share/gnome-shell/lock-warning-shown"
chmod 644 "$ROOT/etc/skel/.local/share/gnome-shell/lock-warning-shown"

install -m 644 "$SRC/no-bloat.pref" "$ROOT/etc/apt/preferences.d/no-bloat.pref"
install -m 644 "$SRC/99ammonite-norecommends" "$ROOT/etc/apt/apt.conf.d/99ammonite-norecommends"
install -m 644 "$SRC/10-ammonite-manage-all.conf" "$ROOT/etc/NetworkManager/conf.d/10-ammonite-manage-all.conf"
# 2026-12-26 (#47): passwordless sudo for the live user, formerly written by lib-live.sh ensure_live_user.
install -m 440 "$SRC/90-ammonite-live.sudoers" "$ROOT/etc/sudoers.d/90-ammonite-live"

# 2026-12-29 (#77): growable persistent overlay for the Live USB image.
mkdir -p "$ROOT$PMODDIR" "$ROOT/usr/lib/udev/rules.d"
for f in module-setup.sh ammonite-persist-genrules.sh ammonite-persist.sh; do
  install -m 755 "$PMOD/$f" "$ROOT$PMODDIR/$f"
done
install -m 644 "$PMOD/10-persistence.conf" "$ROOT$PMODDIR/10-persistence.conf"
install -m 644 "$SRC/90-ammonite-persist.rules" "$ROOT/usr/lib/udev/rules.d/90-ammonite-persist.rules"

cat > "$ROOT/DEBIAN/conffiles" <<'EOCF'
/etc/dbus-1/system.d/ammonite-dm-presence.conf
/etc/pam.d/ammonite-autologin
/etc/systemd/system/ammonite-autologin.service
/etc/dconf/db/local.d/01-ammonite-nogdm
/etc/xdg/autostart/ammonite-trust-desktop-icons.desktop
/etc/xdg/autostart/ammonite-recovery-autostart.desktop
/etc/skel/.local/share/gnome-shell/lock-warning-shown
/etc/apt/preferences.d/no-bloat.pref
/etc/apt/apt.conf.d/99ammonite-norecommends
/etc/NetworkManager/conf.d/10-ammonite-manage-all.conf
EOCF

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG (0.2.0-1) stable; urgency=medium

  * Add dracut module 97ammonite-persist for the Live USB image. With
    ammonite.persist=1 on a live boot it grows the persistence partition on the
    boot disk with systemd-repart, resizes its ext4 filesystem and uses it as
    the overlay. Otherwise dracut falls back to a temporary overlay. A udev rule
    keeps the desktop from offering that partition (webaugur/ammonite#77).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.1.3-1) stable; urgency=medium

  * Require ammonite-apt-proxy (>= 0.1.0-1) so the Live ISO discovers a private
    LAN APT cache automatically (webaugur/ammonite#65).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.1.2-1) stable; urgency=medium

  * Open ammonite-recovery automatically when booted with ammonite.recovery=1
    from the Live ISO GRUB recovery entry (webaugur/ammonite#41).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.1.1-1) stable; urgency=medium

  * 0.1.1 (webaugur/ammonite#47): ship /etc/sudoers.d/90-ammonite-live (mode 0440,
    "user ALL=(ALL) NOPASSWD: ALL"), which the Live ISO build wrote by hand in
    lib-live.sh ensure_live_user. Installed systems made by ammonite-install keep
    the live user, so the file stays valid there too.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.1.0-1) stable; urgency=medium

  * Initial release: package Live-ISO-only session glue (autologin, PAM,
    D-Bus DisplayManager presence, desktop launcher trust/activation,
    lock-warning marker, Live APT pins, and NetworkManager manage-all config)
    out of the Live ISO build scripts (webaugur/ammonite#47).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  # Ensure application/x-desktop opens with ammonite-launch-desktop.desktop
  mkdir -p /etc/xdg
  touch /etc/xdg/mimeapps.list
  grep -q '^\[Default Applications\]' /etc/xdg/mimeapps.list || printf '[Default Applications]\n' >> /etc/xdg/mimeapps.list
  sed -i '/^application\/x-desktop=/d' /etc/xdg/mimeapps.list
  sed -i '/^\[Default Applications\]/a application/x-desktop=ammonite-launch-desktop.desktop' /etc/xdg/mimeapps.list

  # Ensure /var/crash exists on slimmed live rootfs
  install -d -m 1777 /var/crash

  # Clean up legacy unpackaged files from older Live ISOs if present and unowned
  for legacy in /usr/local/lib/ammonite-dm-presence \
                /usr/local/lib/ammonite-trust-desktop-icons \
                /etc/systemd/system/ammonite-dm-presence.service; do
    if [ -e "$legacy" ] && ! dpkg-query -S "$legacy" >/dev/null 2>&1; then
      rm -f "$legacy"
    fi
  done

  if command -v systemctl >/dev/null 2>&1; then
    systemctl disable gdm3.service >/dev/null 2>&1 || true
    systemctl disable NetworkManager-wait-online.service >/dev/null 2>&1 || true
    systemctl enable ammonite-dm-presence.service ammonite-autologin.service NetworkManager.service >/dev/null 2>&1 || true
    systemctl set-default graphical.target >/dev/null 2>&1 || true
    if [ -d /run/systemd/system ]; then
      systemctl daemon-reload >/dev/null 2>&1 || true
    fi
  fi

  if command -v dconf >/dev/null 2>&1; then
    dconf update >/dev/null 2>&1 || true
  fi
  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
  fi
fi
exit 0
EOS

cat > "$ROOT/DEBIAN/postrm" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
  if command -v dconf >/dev/null 2>&1; then
    dconf update >/dev/null 2>&1 || true
  fi
  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
  fi
  if [ -d /run/systemd/system ] && command -v systemctl >/dev/null 2>&1; then
    systemctl daemon-reload >/dev/null 2>&1 || true
  fi
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"
sh -n "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"

find "$ROOT/usr" "$ROOT/etc" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END{print s}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: ammonite-apt-proxy (>= 0.1.0-1), ammonite-tracker-schemas (>= 0.1.0-1), python3, python3-gi, gir1.2-glib-2.0, dconf-cli, desktop-file-utils, systemd-repart, e2fsprogs, util-linux
Conflicts: gdm3
Section: misc
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Live ISO session configuration for Ammonite OS (Live ISO only)
 Provides the gdm3-free Wayland autologin stack (ammonite-autologin.service
 and PAM config), D-Bus org.gnome.DisplayManager presence daemon, desktop
 launcher icon/activation helpers, lock-screen warning suppression, Live APT
 pins/norecommends, and NetworkManager manage-all configuration for the
 Ammonite Live ISO, plus the 97ammonite-persist dracut module for a growable
 persistent overlay on Live USB media.
 .
 Intended only for the Live ISO (and display-manager-free installs made from
 it). Do not install on regular GDM workstations.
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
