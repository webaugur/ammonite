#!/usr/bin/env bash
# Build the optional ammonite-recent-nanny .deb (Architecture: all): a small
# Python 3 script plus systemd user timer/path units that keep GTK's
# ~/.local/share/recently-used.xbel (Recent Files) clean and trimmed.
# Usage: packaging/build-recent-nanny-deb.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-recent-nanny
UPSTREAM=0.4.1
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
SRC="$REPO/recent-nanny"
ROOT="${TMPDIR:-/tmp}/ammonite-recent-nanny-root"
UNITDIR=/usr/lib/systemd/user

for f in ammonite-recent-nanny ammonite-recent-nanny.service ammonite-recent-nanny.timer \
         ammonite-recent-nanny.path recent-nanny.conf.example; do
  [ -f "$SRC/$f" ] || { echo "ERROR: missing $SRC/$f" >&2; exit 1; }
done
python3 -m py_compile "$SRC/ammonite-recent-nanny"
find "$SRC" -name __pycache__ -type d -exec rm -rf {} +

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/bin" "$ROOT$UNITDIR/timers.target.wants" \
  "$ROOT$UNITDIR/default.target.wants" "$ROOT/usr/share/doc/$PKG/examples"
install -m 755 "$SRC/ammonite-recent-nanny" "$ROOT/usr/bin/ammonite-recent-nanny"
install -m 644 "$SRC"/ammonite-recent-nanny.{service,timer,path} "$ROOT$UNITDIR/"
ln -s ../ammonite-recent-nanny.timer "$ROOT$UNITDIR/timers.target.wants/ammonite-recent-nanny.timer"
ln -s ../ammonite-recent-nanny.path "$ROOT$UNITDIR/default.target.wants/ammonite-recent-nanny.path"
install -m 644 "$SRC/recent-nanny.conf.example" "$ROOT/usr/share/doc/$PKG/examples/"

cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
  echo "ammonite-recent-nanny: the user timer and path units are enabled via systemd preset symlinks."
  echo "  They start at next login, or now with: systemctl --user daemon-reload"
  echo "  Preview on your list first: ammonite-recent-nanny --dry-run --verbose"
fi
exit 0
EOF
cat > "$ROOT/DEBIAN/prerm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = remove ]; then
  echo "ammonite-recent-nanny: running user units stop at next logout; or now: systemctl --user stop ammonite-recent-nanny.timer ammonite-recent-nanny.path"
fi
exit 0
EOF
chmod 755 "$ROOT" "$ROOT/DEBIAN" "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/prerm"
sh -n "$ROOT/DEBIAN/postinst"
sh -n "$ROOT/DEBIAN/prerm"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * New optional addon: ammonite-recent-nanny keeps GTK's recently-used.xbel
    clean and trimmed (missing files, unmounted removable/network paths,
    remote URIs, entries older than 30 days, more than the 100 newest).
    Runs from a systemd user timer (hourly) and path unit; rewrites only on
    change, atomically, mode 0600.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

find "$ROOT/usr" -type d -exec chmod 755 {} +
find "$ROOT/usr" -type f -exec chmod 644 {} +
chmod 755 "$ROOT/usr/bin/ammonite-recent-nanny"
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

# --- Overlap check against the other Ammonite packages ---
( cd "$ROOT" && find ./usr \( -type f -o -type l \) -printf '/usr/%P\n' ) | LC_ALL=C sort > "$ROOT.paths"
for other in "$REPO"/packaging/out/ammonite-shell_*_amd64.deb \
             "$REPO"/packaging/out/ammonite-replace-nautilus_*_all.deb \
             "$REPO"/packaging/out/ammonite-purge-nautilus_*_all.deb \
             "$REPO"/packaging/out/ammonite-desktop_*_all.deb; do
  [ -f "$other" ] || continue
  OP="$(dpkg-deb -c "$other" | awk '$1 !~ /^d/ {print $6}' | sed 's#^\./#/#' | LC_ALL=C sort -u)"
  CLASH="$(LC_ALL=C comm -12 <(printf '%s\n' "$OP") "$ROOT.paths" | grep -v '^/usr/share/doc/' || true)"
  # doc dirs are shared by name only; compare files
  [ -z "$CLASH" ] || { echo "ERROR: overlap with $(basename "$other"):" >&2; echo "$CLASH" >&2; exit 1; }
done
echo "Overlap check OK: no files shared with the other Ammonite packages"
rm -f "$ROOT.paths"

SIZE="$(du -ks "$ROOT/usr" | cut -f1)"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: python3
Enhances: ammonite-shell
Section: utils
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Keep GTK Recent Files clean and trimmed (Ammonite addon)
 Optional addon that keeps ~/.local/share/recently-used.xbel, the Recent
 Files list used by GTK Open/Save dialogs, clean and trimmed before you need
 it. It drops entries for missing local files, files on removable or network
 mounts that are not currently mounted (without ever touching them),
 non-file URIs, entries older than 30 days, and all but the 100 newest.
 . 
 A systemd user timer (hourly, and 2 minutes after boot) and a path unit
 (whenever the list changes) run /usr/bin/ammonite-recent-nanny. The list is
 rewritten only when something changed, atomically and with mode 0600.
 Settings go in ~/.config/ammonite/recent-nanny.conf.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
