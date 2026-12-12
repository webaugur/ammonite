#!/usr/bin/env bash
# Build the optional ammonite-replace-nautilus .deb (Architecture: all).
#
# Non-destructive takeover: stock nautilus stays installed. This package uses
# dpkg-divert (Debian Policy appendix G) to move nautilus's launcher files aside
# (<path>.nautilus-orig) and installs small replacements that start ammonite-shell.
# Removing the package restores stock Nautilus exactly.
#
# Usage: packaging/build-replace-nautilus-deb.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-replace-nautilus
UPSTREAM=0.4.1
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
# Needs ammonite-shell that claims org.freedesktop.FileManager1 + org.gnome.Nautilus
# when <datadir>/ammonite/replace-nautilus exists (added in 0.3.2-1).
MINSHELL="${AMMONITE_MIN_SHELL:-0.3.2-1}"
ROOT="${TMPDIR:-/tmp}/ammonite-replace-nautilus-root"
SUFFIX=.nautilus-orig

# Every path below is owned by the stock "nautilus" package (verified with dpkg -L).
DIVERTED=(
  /usr/bin/nautilus
  /usr/share/applications/org.gnome.Nautilus.desktop
  /usr/share/dbus-1/services/org.freedesktop.FileManager1.service
  /usr/share/dbus-1/services/org.gnome.Nautilus.service
)

cd "$REPO"
for p in "${DIVERTED[@]}"; do
  owner="$(dpkg -S "$p" 2>/dev/null | grep -v "^diversion " | cut -d: -f1 || true)"
  printf "%s\n" "$owner" | tr "," "\n" | tr -d " " | grep -qx nautilus || { echo "ERROR: $p is not owned by nautilus (owner: '$owner')" >&2; exit 1; }
done

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/bin" "$ROOT/usr/share/applications" \
         "$ROOT/usr/share/dbus-1/services" "$ROOT/usr/share/ammonite" "$ROOT/usr/share/doc/$PKG"

# /usr/bin/nautilus -> Ammonite. --gapplication-service (D-Bus activation) and
# --new-window etc. are all understood by ammonite-shell. Escape hatch for
# the stock binary: AMMONITE_USE_STOCK_NAUTILUS=1 nautilus
cat > "$ROOT/usr/bin/nautilus" <<'EOF'
#!/bin/sh
# Installed by ammonite-replace-nautilus (dpkg-divert). Stock binary: /usr/bin/nautilus.nautilus-orig
if [ -n "${AMMONITE_USE_STOCK_NAUTILUS:-}" ] && [ -x /usr/bin/nautilus.nautilus-orig ]; then
  exec /usr/bin/nautilus.nautilus-orig "$@"
fi
exec /usr/bin/ammonite-shell "$@"
EOF

# Same desktop-file ID as stock Nautilus, so gnome-mimeapps.list / ubuntu-mimeapps.list
# (inode/directory=org.gnome.Nautilus.desktop), the dock favorite and the GNOME Shell
# search provider (DesktopId=org.gnome.Nautilus.desktop) all keep working untouched.
cat > "$ROOT/usr/share/applications/org.gnome.Nautilus.desktop" <<'EOF'
[Desktop Entry]
Name=Files
Comment=Access and organize files (Ammonite spatial file manager)
Keywords=folder;manager;explore;disk;filesystem;spatial;nautilus;ammonite;
Exec=ammonite-shell --new-window %U
Icon=com.webaugur.Ammonite
Terminal=false
Type=Application
StartupNotify=true
StartupWMClass=com.webaugur.Ammonite
Categories=GNOME;GTK;Utility;Core;FileManager;
MimeType=inode/directory;
X-GNOME-UsesNotifications=true
Actions=new-window;

[Desktop Action new-window]
Name=New Window
Exec=ammonite-shell --new-window
EOF

# ammonite-shell claims both bus names when the marker below exists, so D-Bus
# activation of either service file starts Ammonite and is answered by it.
for n in org.freedesktop.FileManager1 org.gnome.Nautilus; do
  cat > "$ROOT/usr/share/dbus-1/services/$n.service" <<EOF
[D-BUS Service]
Name=$n
Exec=/usr/bin/ammonite-shell --gapplication-service
EOF
done

cat > "$ROOT/usr/share/ammonite/replace-nautilus" <<'EOF'
This file is installed by ammonite-replace-nautilus. While it exists, ammonite-shell
claims org.freedesktop.FileManager1 and org.gnome.Nautilus on the session bus.
EOF

# --- Maintainer scripts (diversion list baked in) ---
LIST="${DIVERTED[*]}"
cat > "$ROOT/DEBIAN/preinst" <<EOF
#!/bin/sh
set -e
PKG=$PKG
SUFFIX=$SUFFIX
case "\$1" in
  install|upgrade)
    for f in $LIST; do
      # idempotent: re-adding our own identical diversion is a no-op
      dpkg-divert --package "\$PKG" --add --rename --divert "\$f\$SUFFIX" "\$f"
    done
    ;;
  abort-upgrade) ;;
  *) echo "preinst called with unknown argument '\$1'" >&2; exit 1 ;;
esac
exit 0
EOF
cat > "$ROOT/DEBIAN/postrm" <<EOF
#!/bin/sh
set -e
PKG=$PKG
SUFFIX=$SUFFIX
case "\$1" in
  remove|abort-install|disappear)
    for f in $LIST; do
      # our replacement files are already gone; only undo diversions that are ours
      if [ "\$(dpkg-divert --listpackage "\$f")" = "\$PKG" ]; then
        dpkg-divert --package "\$PKG" --remove --rename --divert "\$f\$SUFFIX" "\$f"
      fi
    done
    if [ "\$1" = remove ] && command -v update-desktop-database >/dev/null 2>&1; then
      update-desktop-database -q /usr/share/applications || true
    fi
    ;;
  purge|upgrade|failed-upgrade|abort-upgrade) ;;
  *) echo "postrm called with unknown argument '\$1'" >&2; exit 1 ;;
esac
exit 0
EOF
cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
  fi
fi
exit 0
EOF
chmod 755 "$ROOT" "$ROOT/DEBIAN"
chmod 755 "$ROOT/DEBIAN/preinst" "$ROOT/DEBIAN/postrm" "$ROOT/DEBIAN/postinst"
for s in preinst postrm postinst; do sh -n "$ROOT/DEBIAN/$s"; done

# --- Overlap checks ---
( cd "$ROOT" && find ./usr -type f -printf '/usr/%P\n' ) | LC_ALL=C sort > "$ROOT.paths"
EXPECT="$(printf '%s\n' "${DIVERTED[@]}" | LC_ALL=C sort)"
NAUT="$(for p in nautilus nautilus-data libnautilus-extension4; do dpkg -L "$p" 2>/dev/null; done | LC_ALL=C sort -u)"
SHARED="$(LC_ALL=C comm -12 <(printf '%s\n' "$NAUT") "$ROOT.paths" || true)"
[ "$SHARED" = "$EXPECT" ] || { echo "ERROR: paths shared with nautilus packages differ from the diversion list:" >&2; echo "$SHARED" >&2; exit 1; }
SHELLDEB="$(ls -t "$REPO"/packaging/out/ammonite-shell_*_amd64.deb 2>/dev/null | head -1 || true)"
if [ -n "$SHELLDEB" ]; then
  SHELLPATHS="$(dpkg-deb -c "$SHELLDEB" | awk '$1 !~ /^d/ {print $6}' | sed 's/^\.//' | LC_ALL=C sort)"
  CLASH="$(LC_ALL=C comm -12 <(printf '%s\n' "$SHELLPATHS") "$ROOT.paths" || true)"
  [ -z "$CLASH" ] || { echo "ERROR: overlap with $(basename "$SHELLDEB"):" >&2; echo "$CLASH" >&2; exit 1; }
  echo "Overlap check OK: 0 paths shared with $(basename "$SHELLDEB"); the only nautilus paths shipped are the ${#DIVERTED[@]} diverted ones"
fi
rm -f "$ROOT.paths"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Optional addon: dpkg-divert stock Nautilus launcher, desktop entry and D-Bus
    service files to ammonite-shell. Stock nautilus stays installed.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

find "$ROOT/usr" -type d -exec chmod 755 {} +
find "$ROOT/usr" -type f -perm /111 -exec chmod 755 {} +
find "$ROOT/usr" -type f ! -perm /111 -exec chmod 644 {} +
chmod 755 "$ROOT/usr/bin/nautilus"
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | cut -f1)"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: ammonite-shell (>= $MINSHELL), nautilus
Enhances: ammonite-shell
Section: utils
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Make Ammonite the system file manager in place of Nautilus
 Optional addon for ammonite-shell. Uses dpkg-divert so stock Nautilus stays
 installed and untouched: /usr/bin/nautilus, the "Files" desktop entry
 (inode/directory handler) and the org.freedesktop.FileManager1 and
 org.gnome.Nautilus D-Bus service files are redirected to ammonite-shell.
 Removing this package restores stock Nautilus exactly.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
