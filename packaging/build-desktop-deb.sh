#!/usr/bin/env bash
# Build the optional ammonite-desktop .deb (Architecture: all): the
# ammonite-desktop@webaugur.com GNOME Shell 50 extension that pins
# "ammonite-shell --desktop" to the desktop layer (an alternative to DING).
# Usage: packaging/build-desktop-deb.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-desktop
UPSTREAM=0.4.41
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
# --desktop / --close-desktop were added in ammonite-shell 0.4.0-1; the
# transporter beam-in this package turns on at login was ported from the boot
# preview in ammonite-shell 0.4.11-1.
MINSHELL="${AMMONITE_MIN_SHELL:-0.4.19-1}"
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
install -m 644 "$SRC/metadata.json" "$SRC/extension.js" "$SRC/startupFade.js" "$ROOT$EXTDIR/"

# 2026-12-18: inbound filesystem access only over SSH/encrypted tunnels (David).
# zfs-share.service is masked the same way the Live ISO masks casper-md5check and
# Plymouth: an /etc/systemd/system/<unit> -> /dev/null symlink owned by the package.
# The SMB/NFS server, discovery and mount packages are pinned to -1 (never installed,
# now or on future upgrades), the same mechanism as the Live ISO no-bloat.pref for
# snapd/firefox. No Conflicts:, so upgrading never removes or holds back packages;
# already-installed ones are removed with apt purge. Client libraries (libsmbclient0,
# libnfs14, samba-common) are deliberately not listed.
mkdir -p "$ROOT/etc/systemd/system" "$ROOT/etc/apt/preferences.d"
ln -s /dev/null "$ROOT/etc/systemd/system/zfs-share.service"
# 2026-12-18 (David, from systemd-analyze): mask unused boot services. Masked, not
# purged, because their packages are needed or depended on: grub2-common (GRUB
# binaries), lvm2 (libvirt-daemon-driver-storage-logical Depends on it),
# ubuntu-drivers-common / gpu-manager (ubuntu-desktop-minimal Depends on it),
# cups-daemon (kept installed; libcups2t64 stays), wpasupplicant
# (ubuntu-desktop-minimal Depends on it; masking disables Wi-Fi until unmasked).
# systemd-udev-settle is deliberately NOT masked: zfs-import-cache.service and
# zfs-load-module.service have Requires=systemd-udev-settle.service.
for u in grub-initrd-fallback.service grub2-common.service lvm2-monitor.service \
         gpu-manager.service cups.service cups.socket cups.path cups-browsed.service \
         wpa_supplicant.service; do
  ln -s /dev/null "$ROOT/etc/systemd/system/$u"
done

# 2026-12-27 (webaugur/ammonite#69): wpa_supplicant.service is intentionally masked
# above to disable Wi-Fi at boot. Tell NetworkManager not to manage Wi-Fi devices so
# machines with a Wi-Fi adapter (such as Thumper's unused USB dongle) do not loop
# retrying D-Bus activation of the masked wpa_supplicant service on every boot/resume.
# Uses a [device-*] section instead of [keyfile] unmanaged-devices so Ubuntu's
# /usr/lib/NetworkManager/conf.d/10-globally-managed-devices.conf is not clobbered.
mkdir -p "$ROOT/etc/NetworkManager/conf.d"
cat > "$ROOT/etc/NetworkManager/conf.d/90-ammonite-unmanaged-wifi.conf" <<'EOF'
# ammonite-desktop (webaugur/ammonite#69): wpa_supplicant.service is masked to
# disable Wi-Fi at boot; keep NetworkManager from managing Wi-Fi devices so it
# does not repeatedly try to D-Bus-activate the masked wpa_supplicant service.
[device-ammonite-unmanaged-wifi]
match-device=type:wifi
managed=0
EOF
cat > "$ROOT/etc/apt/preferences.d/ammonite-desktop-ssh-only-files.pref" <<'EOF'
# ammonite-desktop: inbound filesystem access only over SSH and encrypted tunnels.
# Never install SMB/NFS server, discovery or mount daemons (client libraries stay).
Package: samba samba-common-bin wsdd nfs-common nfs-kernel-server rpcbind
Pin: release *
Pin-Priority: -1

# 2026-12-18: unused boot services whose packages nothing depends on.
Package: networkd-dispatcher rsyslog
Pin: release *
Pin-Priority: -1
EOF

# 2026-12-18 (David, from systemd-analyze): start Docker/containerd and libvirt only on
# demand. Preset (read on package install / systemctl preset; first match wins, and
# /etc/systemd/system-preset overrides /usr/lib): socket units enabled, the daemons
# disabled so they start when a client connects. postinst applies the same to systems
# where docker/libvirt are already installed. Sockets are activated by a client
# connection (docker CLI, virt-manager, virsh), never at boot.
mkdir -p "$ROOT/usr/lib/systemd/system-preset"
cat > "$ROOT/usr/lib/systemd/system-preset/80-ammonite-ondemand.preset" <<'EOF'
# ammonite-desktop: Docker and libvirt start on demand through their sockets.
disable docker.service
disable containerd.service
enable docker.socket
disable libvirtd.service
disable virtlockd.service
disable virtlogd.service
enable libvirtd.socket
enable libvirtd-ro.socket
enable libvirtd-admin.socket
enable virtlockd.socket
enable virtlogd.socket
EOF

# fwupd-refresh.timer (fwupd): OnCalendar=*-*-* *:00:00, RandomizedDelaySec=1h,
# Persistent=true. Persistent=true replays a missed hourly run as soon as the timer
# starts at boot, and the random delay can put that run inside the boot window;
# fwupdmgr refresh then D-Bus-activates fwupd.service. Persistent=false stops the
# catch-up run; the hourly schedule stays, so metadata still refreshes after boot.
mkdir -p "$ROOT/etc/systemd/system/fwupd-refresh.timer.d"
cat > "$ROOT/etc/systemd/system/fwupd-refresh.timer.d/10-ammonite-defer.conf" <<'EOF'
# ammonite-desktop: no catch-up metadata refresh at boot (fwupd itself stays D-Bus activated).
[Timer]
Persistent=false
EOF

# journald: cap disk use so systemd-journal-flush and journal reads stay small.
mkdir -p "$ROOT/etc/systemd/journald.conf.d"
cat > "$ROOT/etc/systemd/journald.conf.d/10-ammonite-journal.conf" <<'EOF'
# ammonite-desktop: cap the persistent journal.
[Journal]
SystemMaxUse=256M
MaxRetentionSec=14day
Compress=yes
EOF

# 2026-12-18: signed Ammonite APT repository config shipped by the package, so every
# install (including the Live ISO and systems installed from it) can apt update/upgrade
# Ammonite packages. Same file and key as Tower5810's /etc/apt/sources.list.d/ammonite.list.
mkdir -p "$ROOT/etc/apt/sources.list.d" "$ROOT/etc/apt/keyrings"
echo "deb [arch=amd64 signed-by=/etc/apt/keyrings/ammonite-archive-keyring.gpg] https://webaugur.github.io/ammonite stable main" \
  > "$ROOT/etc/apt/sources.list.d/ammonite.list"
install -m 644 "$REPO/packaging/desktop/ammonite-archive-keyring.gpg" "$ROOT/etc/apt/keyrings/ammonite-archive-keyring.gpg"

# 2026-12-18: shutdown/reboot hang. logind gives login session scopes TimeoutStopUSec=90s;
# when gnome-session-init-worker does not exit on SIGTERM/SIGHUP at reboot, the session
# scope waits the full 90 s before SIGKILL, and ammonite-splash-shutdown.service (ordered
# After=user.slice) cannot start the CRT power-off until then. systemd reads drop-ins from
# the dash-truncated prefix directory session-.scope.d for every session-N.scope.
mkdir -p "$ROOT/etc/systemd/system/session-.scope.d"
cat > "$ROOT/etc/systemd/system/session-.scope.d/10-ammonite-stop-timeout.conf" <<'EOF'
# ammonite-desktop: do not let a login session that ignores SIGTERM hold shutdown/reboot
# for logind's default 90 s before the CRT power-off animation can start.
[Scope]
TimeoutStopSec=5s
EOF

# 2026-12-18 (webaugur/ammonite#43): package desktop dconf defaults and
# paired Wild Potato light/dark wallpapers from ammonite-chrome so Display Mode
# Light/Dark switches wallpapers out of the box without Live ISO script injection.
mkdir -p "$ROOT/etc/dconf/profile" "$ROOT/etc/dconf/db/local.d"
cat > "$ROOT/etc/dconf/profile/user" <<'EOF'
user-db:user
system-db:local
EOF

cat > "$ROOT/etc/dconf/db/local.d/00-ammonite" <<'EOF'
# Ammonite desktop defaults
[org/gnome/shell]
enabled-extensions=['ammonite-desktop@webaugur.com', 'apps-menu@gnome-shell-extensions.gcampax.github.com', 'places-menu@gnome-shell-extensions.gcampax.github.com', 'top-menubar@webaugur.com', 'ammonite-sound-nanny@webaugur.com', 'ammonite-help@webaugur.com', 'ammonite-link@webaugur.com', 'ammonite-dumper@webaugur.com', 'ammonite-tv-remote@webaugur.com']
disable-user-extensions=false
welcome-dialog-last-shown-version='999'

[org/gnome/desktop/interface]
icon-theme='Ammonite-Cherokee-WildPotato'
accent-color='green'
color-scheme='prefer-dark'

[org/gnome/desktop/background]
picture-uri='file:///usr/share/ammonite-chrome/clans/wallpapers/wildpotato-light.jpg'
picture-uri-dark='file:///usr/share/ammonite-chrome/clans/wallpapers/wildpotato-dark.jpg'
picture-options='zoom'

[org/gnome/desktop/screensaver]
picture-uri='file:///usr/share/ammonite-chrome/clans/wallpapers/wildpotato-dark.jpg'

[org/gnome/shell/extensions/ammonite-help]
show-panel-button=true
EOF

cat > "$ROOT/etc/dconf/db/local.d/02-ammonite-polish" <<'EOF'
# Ammonite desktop polish: land on the desktop, default dock favorites
[org/gnome/shell]
start-in-overview=false
favorite-apps=['com.webaugur.Ammonite.desktop', 'com.webaugur.AmmoniteChrome.desktop', 'org.gnome.Ptyxis.desktop', 'com.webaugur.Ammonite.TimeSlider.desktop', 'org.gnome.Settings.desktop', 'ammonite-brave.desktop']
EOF

# 2026-12-18 (webaugur/ammonite#42, #43): expose ammonite-chrome's Cherokee Seven Clans
# icon themes under /usr/share/icons/ via symlinks (zero file duplication, no hicolor overwrite)
# so icon-theme='Ammonite-Cherokee-WildPotato' works out of the box for every user.
mkdir -p "$ROOT/usr/share/icons"
for theme in Ammonite-Cherokee Ammonite-Cherokee-Bird Ammonite-Cherokee-Blue              Ammonite-Cherokee-Deer Ammonite-Cherokee-LongHair Ammonite-Cherokee-Paint              Ammonite-Cherokee-WildPotato Ammonite-Cherokee-Wolf; do
  ln -s "/usr/share/ammonite-chrome/clans/icons/$theme" "$ROOT/usr/share/icons/$theme"
done

cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
  echo "ammonite-desktop: DING is left enabled. To switch each user's desktop to Ammonite, run (as that user):"
  echo "  gnome-extensions disable ding@rastersoft.com && gnome-extensions enable ammonite-desktop@webaugur.com"
  # zfs-share.service ships masked (-> /dev/null); stop it if it is running.
  if [ -d /run/systemd/system ] && command -v systemctl >/dev/null 2>&1; then
    systemctl stop zfs-share.service grub-initrd-fallback.service grub2-common.service \
      lvm2-monitor.service gpu-manager.service cups.service cups.socket cups.path \
      cups-browsed.service wpa_supplicant.service >/dev/null 2>&1 || true
  fi
  if [ -d /run/systemd/system ] && command -v nmcli >/dev/null 2>&1; then
    nmcli general reload conf >/dev/null 2>&1 || true
  fi
  left=
  for p in samba samba-common-bin wsdd nfs-common nfs-kernel-server rpcbind; do
    if [ "$(dpkg-query -W -f='${db:Status-Status}' "$p" 2>/dev/null || true)" = installed ]; then
      left="$left $p"
    fi
  done
  for p in networkd-dispatcher rsyslog; do
    if [ "$(dpkg-query -W -f='${db:Status-Status}' "$p" 2>/dev/null || true)" = installed ]; then
      left="$left $p"
    fi
  done
  if [ -n "$left" ]; then
    echo "ammonite-desktop: SMB/NFS server or excluded service packages still installed:$left"
    echo "  inbound file access should be SSH-only; remove them with: sudo apt-get purge$left && sudo apt-get autoremove --purge"
  fi
  # 2026-12-18: on-demand Docker/libvirt. Only disable/enable (symlink changes); running
  # daemons and containers are left alone. Guarded by unit file existence.
  unit_file() {
    for d in /etc/systemd/system /run/systemd/system /usr/lib/systemd/system /lib/systemd/system; do
      [ -e "$d/$1" ] && return 0
    done
    return 1
  }
  if command -v systemctl >/dev/null 2>&1; then
    if unit_file docker.socket; then
      systemctl disable docker.service containerd.service >/dev/null 2>&1 || true
      systemctl enable docker.socket >/dev/null 2>&1 || true
    fi
    if unit_file libvirtd.socket; then
      systemctl disable libvirtd.service virtlockd.service virtlogd.service >/dev/null 2>&1 || true
      systemctl enable libvirtd.socket libvirtd-ro.socket libvirtd-admin.socket \
        virtlockd.socket virtlogd.socket >/dev/null 2>&1 || true
    fi
    if [ -d /run/systemd/system ]; then
      systemctl daemon-reload >/dev/null 2>&1 || true
    fi
  fi
  # Trim existing journals to the new cap (safe while journald runs).
  if command -v journalctl >/dev/null 2>&1; then
    journalctl --vacuum-size=256M --vacuum-time=14d >/dev/null 2>&1 || true
  fi
  # Compile /etc/dconf/db/local.d/* into /etc/dconf/db/local.
  if command -v dconf >/dev/null 2>&1; then
    dconf update >/dev/null 2>&1 || true
  fi
fi
exit 0
EOF
chmod 755 "$ROOT" "$ROOT/DEBIAN" "$ROOT/DEBIAN/postinst"
sh -n "$ROOT/DEBIAN/postinst"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Require ammonite-link (>= 0.4.1-1), which replaces ammonite-ssh-config
    (renamed; the transitional ammonite-ssh-config pulls it in), plus
    ammonite-doclog (>= 1.1.0-1) and ammonite-help (>= 0.1.3-1); enable the
    ammonite-link@webaugur.com GNOME Shell extension by default
    (webaugur/ammonite#80, #92).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.40-1) stable; urgency=medium

  * Require lan-mouse (>= 0.12.0-1), Lan Mouse 0.12.0 mouse and keyboard
    sharing between computers on the LAN, packaged for Ammonite
    (webaugur/ammonite#79).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.39-1) stable; urgency=medium

  * Require ammonite-sound-nanny (>= 0.3.0-1), which tells apart sound cards
    with the same description and keeps manual output selections
    (webaugur/ammonite-sound-nanny#1).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.38-1) stable; urgency=medium

  * Require ammonite-ssh-config (>= 0.3.0-1) and ammonite-top-menubar
    (>= 2.2-14) for automatic Wake-on-LAN and shared MAC addresses in SSH config.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.37-1) stable; urgency=medium

  * Require ammonite-ssh-config (>= 0.2.1-1), fixing the crash when selecting
    a host on the Hosts tab (webaugur/ammonite-ssh-config#1).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.36-1) stable; urgency=medium

  * Require ammonite-ssh-config (>= 0.2.0-1), adding the Hosts tab for
    discovering SSH servers and distributing and rotating SSH keys
    (webaugur/ammonite#68).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.35-1) stable; urgency=medium

  * Depend on ammonite-ssh-config (>= 0.1.0-1), the SSH key manager
    (webaugur/ammonite#68).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.34-1) stable; urgency=medium

  * Keep hot corners active in fullscreen by default, controlled by
    com.webaugur.ammonite.preferences hot-corners-in-fullscreen. Require
    ammonite-shell (>= 0.4.19-1), which provides the setting and its toggle
    in Preferences > Mutter (webaugur/ammonite#66).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.33-1) stable; urgency=medium

  * Depend on ammonite-brave (>= 0.1.0-1), which configures Brave's official
    APT repository and adds an on-demand installer to the desktop and dash.
    Brave itself is not installed automatically.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.32-1) stable; urgency=medium

  * Enable Ammonite Sound Nanny, Help (including its top-bar button), Dumper
    and TV Remote by default alongside the top menubar, for Live ISO and
    installed systems. User dconf settings still take precedence.
  * Depend on ammonite-top-menubar (>= 2.2-13), ammonite-dumper and
    ammonite-tv-remote.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.29-1) stable; urgency=medium

  * Ship /etc/NetworkManager/conf.d/90-ammonite-unmanaged-wifi.conf
    ([device-ammonite-unmanaged-wifi] match-device=type:wifi, managed=0) and
    reload NetworkManager config in postinst so machines with a Wi-Fi adapter
    no longer loop retrying D-Bus activation of the intentionally masked
    wpa_supplicant.service (webaugur/ammonite#69).
  * Require ammonite-top-menubar (>= 2.2-12) for the no-Bluetooth-hardware fix
    (webaugur/ammonite-top-menubar#11) and Power -> Wake submenu.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.28-1) stable; urgency=medium

  * Depend on midisport-firmware (Ubuntu multiverse) so M-Audio MidiSport USB
    MIDI interfaces get their firmware by default, including on the Live ISO.
  * Require ammonite-apt-proxy (>= 0.1.1-1), which ships the Ubuntu multiverse
    APT source.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.27-1) stable; urgency=medium

  * Require ammonite-apt-proxy (>= 0.1.0-1) to discover a private LAN APT cache
    automatically (webaugur/ammonite#65).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.26-1) stable; urgency=medium

  * Crossfade from the boot splash to the desktop over 550 ms with a separate,
    non-reactive cover that a 4 second failsafe always removes
    (webaugur/ammonite#15).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.25-1) stable; urgency=medium

  * Require ammonite-initramfs (>= 0.2.0-1), ammonite-splash (>= 0.1.17-1) and
    dracut; conflict with the retired initramfs-tools and casper stacks
    (webaugur/ammonite#41, #40, #15).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.23-1) stable; urgency=medium

  * Depend on ammonite-spdif-audio (>= 0.3.0-1), which brings ammonite-dcaenc
    (live DTS 5.1 encoding) and the dts-live test burst / live-dts mode in
    ammonite-spdif-probe (webaugur/ammonite#57).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.22-1) stable; urgency=medium

  * Depend on ammonite-spdif-audio (>= 0.1.0-1): optical/coaxial S/PDIF
    passthrough (PCM, AC-3, DTS), live 5.1 AC-3 encoding, and the
    ammonite-spdif-probe codec report and test-burst picker
    (webaugur/ammonite#57).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.21-1) stable; urgency=medium

  * Replace sanoid with ammonite-snapshot (>= 0.1.0-1), a minimal Rust ZFS
    snapshot manager that keeps sanoid-compatible autosnap_* snapshots for
    Time Slider, dropping sanoid and its Perl dependency chain.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.20-1) stable; urgency=medium

  * Depend on dracut and ammonite-initramfs (promoted from Recommends) as part
    of unified dracut initramfs everywhere (webaugur/ammonite#41).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.19-1) stable; urgency=medium

  * Depend on ammonite-priority (>= 0.1.0-1) for systemd cgroup v2 priority
    tiering (io/cpuset delegation, Tier 1 session.slice > Tier 2
    ammonite-io.slice > app.slice > background.slice; webaugur/ammonite#37).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.18-1) stable; urgency=medium

  * Depend on ammonite-zram (>= 0.1.0-1) and ammonite-splash (>= 0.1.14-1)
    so dynamic zram compressed swap and the updated splash/Plymouth setup
    propagate to both installed desktops and the Live ISO (webaugur/ammonite#47).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.18-1) stable; urgency=medium

  * Spatial mode: hide the always-disabled Back/Forward buttons on the Files
    toolbar and narrow-width action bar; they appear only in browser-mode
    windows. Remove Open Parent from the Go menu (webaugur/ammonite#56).
    Export win.ammonite-spatial so the top-left Ammonite menu can do the same.

$PKG (0.4.17-1) stable; urgency=medium

  * Default dock favorites use com.webaugur.Ammonite.desktop and depend on
    ammonite-shell (>= 0.4.16-1) so Files windows group under one dock icon
    (webaugur/ammonite#35).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.16-1) stable; urgency=medium

  * Depend on ammonite-chrome (>= 0.2.9-1), ammonite-top-menubar (>= 2.2-12) and
    ammonite-themes-unix (>= 0.1.0-1) so fresh installs and the Live ISO get the
    dynamic Light/Dark switching (GTK4/GTK3 clan palettes, top bar, menus, dock).

  * Depend on ammonite-chrome (>= 0.2.6-1) and ammonite-themes-unix (>= 0.1.0-1)
    to ship the formalized Theme Group -> Clans chooser and all 13 UNIX Clans
    alongside the default Cherokee Wild Potato Clan (webaugur/ammonite#48).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.14-1) stable; urgency=medium

  * Default desktop theme to Wild Potato Clan in /etc/dconf/db/local.d/00-ammonite:
    icon-theme='Ammonite-Cherokee-WildPotato', accent-color='green',
    color-scheme='prefer-dark', paired with wildpotato-light.jpg and
    wildpotato-dark.jpg wallpapers (webaugur/ammonite#42, #43).
  * Symlink the 8 Ammonite-Cherokee* icon themes from
    /usr/share/ammonite-chrome/clans/icons/ into /usr/share/icons/ without
    touching hicolor or duplicating files.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.13-1) stable; urgency=medium

  * Ship /etc/dconf/profile/user, /etc/dconf/db/local.d/00-ammonite (with
    paired wildpotato-light.jpg and wildpotato-dark.jpg from ammonite-chrome
    so Display Mode Light/Dark swaps wallpapers out of the box), and
    /etc/dconf/db/local.d/02-ammonite-polish, running dconf update in postinst
    (webaugur/ammonite#43).
  * Depend on ammonite-time-slider, ammonite-beadm, ammonite-dtrace-kit, and
    chrome-polish (>= 1.1.0) (webaugur/ammonite#45, #46).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.12-1) stable; urgency=medium

  * Ships the signed Ammonite APT source /etc/apt/sources.list.d/ammonite.list and
    /etc/apt/keyrings/ammonite-archive-keyring.gpg (key A59DA460B1958BF6).
  * Depends on the current Ammonite suite: ammonite-shell >= 0.4.14-1 (desktop
    launchers shown without the literal .desktop suffix), ammonite-top-menubar
    >= 2.2-3, ammonite-splash >= 0.1.10-1, ammonite-coredump,
    ammonite-initramfs (Recommends: it needs dracut, which the Live ISO does not use),
    ammonite-sound-nanny (>= 0.3.0-1), ammonite-chrome, chrome-polish, ammonite-help,
    ammonite-wallpapers, ammonite-fonts-noto, ammonite-lang-chr (ammonite-gdm-theme is left out: it depends on gdm3, which the Live ISO does not use).
  * Shutdown/reboot: ships /etc/systemd/system/session-.scope.d/10-ammonite-stop-timeout.conf
    (TimeoutStopSec=5s) so a login session that does not exit cannot hold the
    shutdown for logind's 90 s default before the CRT power-off runs.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG ($DEBVER) stable; urgency=medium

  * On-demand Docker and libvirt: ships
    /usr/lib/systemd/system-preset/80-ammonite-ondemand.preset (disable
    docker.service, containerd.service, libvirtd.service, virtlockd.service,
    virtlogd.service; enable docker.socket, libvirtd.socket,
    libvirtd-ro.socket, libvirtd-admin.socket, virtlockd.socket,
    virtlogd.socket). postinst applies the same, guarded by unit existence,
    without stopping running daemons or containers.
  * fwupd: ships fwupd-refresh.timer.d/10-ammonite-defer.conf with
    Persistent=false, so a missed hourly refresh is not replayed at boot
    (fwupd.service stays D-Bus activated).
  * journald: ships journald.conf.d/10-ammonite-journal.conf
    (SystemMaxUse=256M, MaxRetentionSec=14day, Compress=yes); postinst runs
    journalctl --vacuum-size=256M --vacuum-time=14d.

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.10-1) stable; urgency=medium

  * Inbound filesystem access only over SSH and encrypted tunnels: ships
    /etc/systemd/system/zfs-share.service -> /dev/null (zfs-share masked;
    zfsutils-linux itself stays installed) and an apt pin (-1) that keeps the
    SMB/NFS server, discovery and mount packages samba, samba-common-bin,
    wsdd, nfs-common, nfs-kernel-server and rpcbind from being installed.
    Client libraries libsmbclient0 and libnfs14 are unaffected. No Conflicts,
    so upgrades are never held back; postinst reports any of those packages
    that are still installed and the apt purge command to remove them.
  * Boot services from systemd-analyze: ships /dev/null masks for
    grub-initrd-fallback.service, grub2-common.service, lvm2-monitor.service,
    gpu-manager.service, cups.service (plus cups.socket, cups.path and
    cups-browsed.service) and wpa_supplicant.service; masks keep the owning
    packages (grub2-common, lvm2, ubuntu-drivers-common, cups-daemon,
    wpasupplicant) installed. Masking wpa_supplicant disables Wi-Fi until it
    is unmasked. networkd-dispatcher and rsyslog are pinned to -1 and
    reported by postinst if still installed. systemd-udev-settle.service is
    not masked because zfs-import-cache.service and zfs-load-module.service
    Require it.
  * Depends on the ZFS + SSH file-access toolkit: zfsutils-linux, zfs-zed,
    sanoid, mbuffer, pv, lz4, zstd, openssh-server, sshfs, smartmontools
    (zfs-dracut is left to the Live ISO installer).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.4.9-1) stable; urgency=medium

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
( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | cut -f1)"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: ammonite-link (>= 0.4.1-1), ammonite-doclog (>= 1.1.0-1), ammonite-brave (>= 0.1.0-1), ammonite-apt-proxy (>= 0.1.1-1), midisport-firmware, ammonite-spdif-audio (>= 0.3.0-1), ammonite-shell (>= $MINSHELL), gnome-shell (>= 50), ammonite-top-menubar (>= 2.2-14), ammonite-dumper (>= 0.2.0-1), ammonite-tv-remote (>= 0.1.2-1), ammonite-splash (>= 0.1.18-1), ammonite-zram (>= 0.1.0-1), ammonite-priority (>= 0.1.0-1), ammonite-initramfs (>= 0.2.1-1), ammonite-zboot (>= 0.1.2-1), dracut, ammonite-coredump, ammonite-sound-nanny (>= 0.3.0-1), lan-mouse (>= 0.12.0-1), ammonite-chrome (>= 0.2.9-1), ammonite-themes-unix (>= 0.1.0-1), chrome-polish (>= 1.1.0), ammonite-help (>= 0.1.3-1), ammonite-wallpapers, ammonite-fonts-noto, ammonite-lang-chr, ammonite-time-slider, ammonite-beadm, ammonite-dtrace-kit, zfsutils-linux, zfs-zed, ammonite-snapshot, mbuffer, pv, lz4, zstd, openssh-server, sshfs, smartmontools
Conflicts: initramfs-tools, zfs-initramfs, casper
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
