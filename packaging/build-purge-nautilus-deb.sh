#!/usr/bin/env bash
# Build the optional ammonite-purge-nautilus .deb (Architecture: all).
#
# Full APT replacement: Conflicts/Replaces nautilus, so installing this package
# removes stock nautilus and this package owns /usr/bin/nautilus, the "Files"
# desktop entry and the FileManager1 / org.gnome.Nautilus D-Bus service files,
# all of which start ammonite-shell. Provides: nautilus (= 1:50.0) keeps
# ubuntu-desktop-minimal (Depends: nautilus) and xdg-desktop-portal-gnome
# (Depends: nautilus (>= 47~beta), which an unversioned Provides would not
# satisfy) installed and satisfied. No dpkg-divert is used.
# To go back: remove this package and reinstall nautilus.
#
# Usage: packaging/build-purge-nautilus-deb.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-purge-nautilus
UPSTREAM=0.4.0
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
# Needs ammonite-shell that claims org.freedesktop.FileManager1 + org.gnome.Nautilus
# when <datadir>/ammonite/replace-nautilus exists (added in 0.3.2-1).
MINSHELL="${AMMONITE_MIN_SHELL:-0.3.2-1}"
# Version provided as "nautilus"; must be >= every versioned reverse dependency
# (xdg-desktop-portal-gnome: nautilus (>= 47~beta)).
PROVIDES_NAUTILUS="${AMMONITE_PROVIDES_NAUTILUS:-1:50.0}"
ROOT="${TMPDIR:-/tmp}/ammonite-purge-nautilus-root"

# Every path below is owned by the stock "nautilus" package (verified with dpkg -L).
OWNED=(
  /usr/bin/nautilus
  /usr/share/applications/org.gnome.Nautilus.desktop
  /usr/share/dbus-1/services/org.freedesktop.FileManager1.service
  /usr/share/dbus-1/services/org.gnome.Nautilus.service
)

cd "$REPO"
for p in "${OWNED[@]}"; do
  owner="$(dpkg -S "$p" 2>/dev/null | grep -v "^diversion " | cut -d: -f1 || true)"
  printf "%s\n" "$owner" | tr "," "\n" | tr -d " " | grep -qx nautilus || { echo "ERROR: $p is not owned by nautilus (owner: '$owner')" >&2; exit 1; }
done

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/bin" "$ROOT/usr/share/applications" \
         "$ROOT/usr/share/dbus-1/services" "$ROOT/usr/share/ammonite" "$ROOT/usr/share/doc/$PKG"

# /usr/bin/nautilus -> Ammonite. --gapplication-service (D-Bus activation) and
# --new-window etc. are all understood by ammonite-shell.
cat > "$ROOT/usr/bin/nautilus" <<'EOF'
#!/bin/sh
# Installed by ammonite-purge-nautilus (stock nautilus removed by APT).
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
This file is installed by ammonite-purge-nautilus. While it exists, ammonite-shell
claims org.freedesktop.FileManager1 and org.gnome.Nautilus on the session bus.
EOF

# --- Maintainer scripts ---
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
cat > "$ROOT/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
case "$1" in
  remove|purge)
    if command -v update-desktop-database >/dev/null 2>&1; then
      update-desktop-database -q /usr/share/applications || true
    fi
    if [ "$1" = remove ] && ! command -v nautilus >/dev/null 2>&1 && [ ! -e /usr/bin/nautilus ]; then
      echo "ammonite-purge-nautilus removed: stock Nautilus is not installed." >&2
      echo "Reinstall it with: sudo apt install nautilus" >&2
    fi
    ;;
  upgrade|failed-upgrade|abort-install|abort-upgrade|disappear) ;;
  *) echo "postrm called with unknown argument '$1'" >&2; exit 1 ;;
esac
exit 0
EOF
chmod 755 "$ROOT" "$ROOT/DEBIAN"
chmod 755 "$ROOT/DEBIAN/postrm" "$ROOT/DEBIAN/postinst"
for s in postrm postinst; do sh -n "$ROOT/DEBIAN/$s"; done

# --- Overlap checks ---
( cd "$ROOT" && find ./usr -type f -printf '/usr/%P\n' ) | LC_ALL=C sort > "$ROOT.paths"
EXPECT="$(printf '%s\n' "${OWNED[@]}" | LC_ALL=C sort)"
NAUT="$(for p in nautilus nautilus-data libnautilus-extension4; do dpkg -L "$p" 2>/dev/null; done | LC_ALL=C sort -u)"
SHARED="$(LC_ALL=C comm -12 <(printf '%s\n' "$NAUT") "$ROOT.paths" || true)"
[ "$SHARED" = "$EXPECT" ] || { echo "ERROR: paths shared with nautilus packages differ from the expected list:" >&2; echo "$SHARED" >&2; exit 1; }
SHELLDEB="$(ls -t "$REPO"/packaging/out/ammonite-shell_*_amd64.deb 2>/dev/null | head -1 || true)"
if [ -n "$SHELLDEB" ]; then
  SHELLPATHS="$(dpkg-deb -c "$SHELLDEB" | awk '$1 !~ /^d/ {print $6}' | sed 's/^\.//' | LC_ALL=C sort)"
  CLASH="$(LC_ALL=C comm -12 <(printf '%s\n' "$SHELLPATHS") "$ROOT.paths" || true)"
  [ -z "$CLASH" ] || { echo "ERROR: overlap with $(basename "$SHELLDEB"):" >&2; echo "$CLASH" >&2; exit 1; }
  echo "Overlap check OK: 0 paths shared with $(basename "$SHELLDEB"); the only nautilus paths shipped are the ${#OWNED[@]} replaced ones"
fi
REPLDEB="$(ls -t "$REPO"/packaging/out/ammonite-replace-nautilus_*_all.deb 2>/dev/null | head -1 || true)"
if [ -n "$REPLDEB" ]; then
  # Conflicts with ammonite-replace-nautilus, but the shipped files must be the same set.
  A="$(dpkg-deb --fsys-tarfile "$REPLDEB" | tar -t | grep -v '/$' | sed 's|^\./|/|' | grep -v '^/usr/share/doc/' | LC_ALL=C sort)"
  B="$(grep -v '^/usr/share/doc/' "$ROOT.paths" | LC_ALL=C sort)"
  [ "$A" = "$B" ] || { echo "ERROR: file set differs from $(basename "$REPLDEB")" >&2; exit 1; }
  T1="$(mktemp -d)"; dpkg-deb -x "$REPLDEB" "$T1"
  cmp -s "$T1/usr/share/applications/org.gnome.Nautilus.desktop" "$ROOT/usr/share/applications/org.gnome.Nautilus.desktop" \
    || { echo "ERROR: desktop entry differs from $(basename "$REPLDEB")" >&2; exit 1; }
  rm -rf "$T1"
  echo "Consistency check OK: same files and identical desktop entry as $(basename "$REPLDEB")"
fi
rm -f "$ROOT.paths"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Optional addon: full APT replacement of stock Nautilus (Conflicts/Replaces
    nautilus, Provides: nautilus (= $PROVIDES_NAUTILUS)). /usr/bin/nautilus, the
    Files desktop entry and the D-Bus service files start ammonite-shell.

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
Depends: ammonite-shell (>= $MINSHELL)
Provides: nautilus (= $PROVIDES_NAUTILUS)
Conflicts: nautilus, ammonite-replace-nautilus
Replaces: nautilus
Enhances: ammonite-shell
Section: utils
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Replace stock Nautilus completely with Ammonite
 Optional addon for ammonite-shell. Removes the stock nautilus package
 (Conflicts/Replaces) and provides nautilus, so ubuntu-desktop-minimal stays
 installed. /usr/bin/nautilus, the "Files" desktop entry (inode/directory
 handler) and the org.freedesktop.FileManager1 and org.gnome.Nautilus D-Bus
 service files start ammonite-shell. To go back to stock Nautilus, remove this
 package and reinstall nautilus.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
