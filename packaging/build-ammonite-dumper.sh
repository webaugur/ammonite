#!/usr/bin/env bash
# Build ammonite-dumper (Architecture: all): GNOME Shell 50 top-bar "Dumper"
# menu (ammonite-dumper@webaugur.com) plus the ammonite-dump helper CLI.
# Bundles are saved under ~/Dumps (mode 0700).
#
# Ships:
#   /usr/lib/ammonite-dumper/ammonite-dump
#   /usr/bin/ammonite-dump -> ../lib/ammonite-dumper/ammonite-dump
#   /usr/share/gnome-shell/extensions/ammonite-dumper@webaugur.com/{metadata.json,extension.js,stylesheet.css}
# postinst only prints the enable hint (same convention as ammonite-top-menubar);
# it never touches dconf or enables the extension for anyone.
#
# Usage: packaging/build-ammonite-dumper.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/dumper"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-dumper
DEBVER="${AMMONITE_DEBVER:-0.2.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"
EXT=ammonite-dumper@webaugur.com

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/share/doc/$PKG" \
  "$ROOT/usr/lib/ammonite-dumper" \
  "$ROOT/usr/bin" \
  "$ROOT/usr/share/gnome-shell/extensions/$EXT"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$SRC/bin/ammonite-dump" "$ROOT/usr/lib/ammonite-dumper/ammonite-dump"
ln -s ../lib/ammonite-dumper/ammonite-dump "$ROOT/usr/bin/ammonite-dump"
for f in metadata.json extension.js stylesheet.css; do
  install -m 644 "$SRC/extension/$f" "$ROOT/usr/share/gnome-shell/extensions/$EXT/$f"
done

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Add read-only priority/cgroup v2 snapshot (priority.txt) to process
    snapshot, live core dump, GPU/shell snapshot, and shell-abort bundles
    (webaugur/ammonite#37).
  * Guard against compositor self-starvation: lower ammonite-dump's own
    nice/ionice and launch heavy captures in background.slice via
    systemd-run --user --scope when available.
  * Show focused window's cgroup slice and nice value in the Dumper menu
    header on open (no background polling).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.1.0-1) stable; urgency=medium

  * Initial release: top-bar Dumper menu and ammonite-dump helper CLI.
    Saves process snapshots, open files/sockets, focused-window screenshots,
    live core dumps (gcore) and SIGABRT core dumps under ~/Dumps.

 -- David L Norris <dave@webaugur.com>  Thu, 25 Dec 2026 02:43:00 -0500
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  echo "ammonite-dumper: installed. Enable the top-bar menu with:"
  echo "  gnome-extensions enable ammonite-dumper@webaugur.com"
  echo "(on Wayland, log out and back in first if the extension is not listed yet)"
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst"
sh -n "$ROOT/DEBIAN/postinst"

find "$ROOT/usr" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | awk '{print $1}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: gnome-shell (>= 45), bash, coreutils, procps, libnotify-bin, xdg-utils
Recommends: gdb, lsof, ptyxis | gnome-terminal | x-terminal-emulator, mesa-utils
Section: gnome
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Dumper top-bar menu and dump helper for Ammonite
 Adds a Dumper menu to the GNOME Shell top bar
 (ammonite-dumper@webaugur.com). Its header shows the focused window's app,
 PID, Wayland/XWayland, size and memory. Menu actions save timestamped
 bundles under ~/Dumps (mode 0700):
 .
  * Process Snapshot (maps, fds, threads, redacted environ, gdb backtrace)
  * Open Files & Sockets
  * Screenshot Focused Window (window.png)
  * Live Core Dump (keep running, via gcore)
  * Crash & Core Dump (SIGABRT, saved by systemd-coredump)
  * GPU / Display / Shell Snapshot (compositor and GPU diagnostics)
  * Recent Core Dumps (coredumpctl list in a terminal)
  * Session: Snapshot + Abort gnome-shell (ends the session)
 .
 The same actions are available from the command line: ammonite-dump --help.
EOC

mkdir -p "$OUT"
dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$OUT/${PKG}_${DEBVER}_all.deb" >/dev/null
echo "$OUT/${PKG}_${DEBVER}_all.deb"
