#!/usr/bin/env bash
# Build the ammonite-shell .deb (side-by-side with stock Nautilus, zero shared paths).
# Usage: packaging/build-deb.sh [outdir]   (default outdir: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-shell
UPSTREAM=0.4.15
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
ARCH="$(dpkg --print-architecture)"
MULTIARCH="$(dpkg-architecture -qDEB_HOST_MULTIARCH)"
BUILD="$REPO/_build-pkg"
STAGE="${TMPDIR:-/tmp}/ammonite-deb-stage"
ROOT="${TMPDIR:-/tmp}/ammonite-deb-root"

cd "$REPO"
if [ ! -f "$BUILD/build.ninja" ]; then
  nice -n19 meson setup "$BUILD" --prefix=/usr --buildtype=release \
    -Dtests=none -Dextensions=false -Ddocs=false -Dpattern-pack=true
else
  nice -n19 meson setup --reconfigure "$BUILD" --prefix=/usr --buildtype=release \
    -Dtests=none -Dextensions=false -Ddocs=false -Dpattern-pack=true >/dev/null
fi
nice -n19 ionice -c3 ninja -C "$BUILD" -j8

# Guard against stale Blueprint UI (0.4.6 shipped a 12-11 properties UI without
# versions_group and crashed in Properties): every compiled .ui must exist and be
# at least as new as its .blp source.
for blp in "$REPO"/src/resources/ui/*.blp; do
  ui="$BUILD/src/resources/ui/$(basename "${blp%.blp}").ui"
  if [ ! -f "$ui" ] || [ "$blp" -nt "$ui" ]; then
    echo "ERROR: stale or missing compiled Blueprint: $ui (source $blp)" >&2; exit 1
  fi
done
echo "Blueprint check OK: all compiled .ui files are up to date"

rm -rf "$STAGE" "$ROOT"
DESTDIR="$STAGE" nice -n19 ionice -c3 ninja -C "$BUILD" install
mkdir -p "$ROOT"
cp -a "$STAGE/." "$ROOT/"

# --- Remove files that collide with, or duplicate, stock Nautilus packages ---
# libnautilus-extension: the binary links the system libnautilus-extension.so.4
# (same exported symbols as ours), so depend on libnautilus-extension4 instead.
rm -rf "$ROOT/usr/include" "$ROOT/usr/share/gir-1.0" \
       "$ROOT/usr/lib/$MULTIARCH/girepository-1.0" \
       "$ROOT/usr/lib/$MULTIARCH/pkgconfig"
rm -f  "$ROOT/usr/lib/$MULTIARCH/"libnautilus-extension.so*
# ontology files are byte-identical to nautilus-data's and read from /usr/share/nautilus
rm -rf "$ROOT/usr/share/nautilus"
# autorun helper + its desktop handler belong to nautilus; Ammonite does not launch it
rm -f  "$ROOT/usr/bin/nautilus-autorun-software" \
       "$ROOT/usr/share/applications/nautilus-autorun-software.desktop"
# generated caches are rebuilt by maintainer scripts
rm -f  "$ROOT/usr/share/glib-2.0/schemas/gschemas.compiled" \
       "$ROOT/usr/share/icons/hicolor/icon-theme.cache" \
       "$ROOT/usr/share/applications/mimeinfo.cache"
find "$ROOT" -type d -empty -delete

# --- Conflict check against every package owning nautilus paths ---
OWNERS="nautilus nautilus-data libnautilus-extension4 libnautilus-extension-dev gir1.2-nautilus-4.0"
: > "$ROOT.nautilus-paths"
for p in $OWNERS; do dpkg -L "$p" 2>/dev/null >> "$ROOT.nautilus-paths" || true; done
( cd "$ROOT" && find . -mindepth 1 \( -type f -o -type l \) -printf '/%P\n' ) | LC_ALL=C sort > "$ROOT.pkg-paths"
LC_ALL=C sort -u "$ROOT.nautilus-paths" > "$ROOT.nautilus-sorted"
OVERLAP="$(LC_ALL=C comm -12 "$ROOT.nautilus-sorted" "$ROOT.pkg-paths" || true)"
if [ -n "$OVERLAP" ]; then
  echo "ERROR: paths overlap with Nautilus packages:" >&2; echo "$OVERLAP" >&2; exit 1
fi
echo "Conflict check OK: 0 overlapping paths with: $OWNERS"
while read -r f; do dpkg -S "$f" </dev/null 2>/dev/null || true; done < "$ROOT.pkg-paths" | grep -v "^$PKG: " > "$ROOT.owners" || true
if [ -s "$ROOT.owners" ]; then echo "ERROR: files owned by installed packages:" >&2; cat "$ROOT.owners" >&2; exit 1; fi
echo "Conflict check OK: no staged file is owned by any installed package"

# --- Dependencies ---
mkdir -p "$ROOT/debian"
cat > "$ROOT/debian/control" <<EOF
Source: $PKG

Package: $PKG
Architecture: $ARCH
EOF
SHLIBS="$(cd "$ROOT" && dpkg-shlibdeps -O -e"usr/bin/$PKG" 2>"$ROOT.shlibdeps.log" | sed 's/^shlibs:Depends=//')" || { cat "$ROOT.shlibdeps.log" >&2; exit 1; }
rm -rf "$ROOT/debian"
EXTRA="gsettings-desktop-schemas, gvfs, libglib2.0-bin, dconf-gsettings-backend | gsettings-backend, libnautilus-extension4, nautilus-data, desktop-file-utils, hicolor-icon-theme, shared-mime-info"
DEPENDS="$(printf '%s, %s\n' "$SHLIBS" "$EXTRA" | sed 's/, /\n/g' | sed 's/^ *//;s/ *$//' | awk 'NF { n=$1; sub(/,$/,"",n); if (n=="libnautilus-extension4" && seen[n]) next; seen[n]=1; print }' | paste -sd, - | sed 's/,/, /g; s/ |,/ |/g; s/  */ /g')"

SIZE="$(du -ks "$ROOT/usr" | cut -f1)"
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/share/doc/$PKG"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: $ARCH
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: $DEPENDS
Recommends: zfsutils-linux
Section: utils
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Ammonite spatial file manager (GNOME 2 style Nautilus fork)
 Ammonite is a fork of GNOME Files (Nautilus 50) that restores the classic
 GNOME 2 spatial file-manager experience: one window per folder, a classic
 menu bar, a status bar, freeform icon positioning, per-folder colors and
 patterns, and an emblems picker. It installs side by side with stock
 Nautilus as /usr/bin/ammonite-shell.
EOF

cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  if command -v glib-compile-schemas >/dev/null 2>&1; then
    glib-compile-schemas /usr/share/glib-2.0/schemas || true
  fi
  if command -v gtk4-update-icon-cache >/dev/null 2>&1; then
    gtk4-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
  elif command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
  fi
  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
  fi
fi
exit 0
EOF
cat > "$ROOT/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
  if command -v glib-compile-schemas >/dev/null 2>&1; then
    glib-compile-schemas /usr/share/glib-2.0/schemas || true
  fi
  if command -v gtk4-update-icon-cache >/dev/null 2>&1; then
    gtk4-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
  elif command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
  fi
  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
  fi
fi
exit 0
EOF
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Ammonite $UPSTREAM package.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

find "$ROOT/usr" -type d -exec chmod 755 {} +
find "$ROOT/usr" -type f -perm /111 -exec chmod 755 {} +
find "$ROOT/usr" -type f ! -perm /111 -exec chmod 644 {} +

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_${ARCH}.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
rm -f "$ROOT".nautilus-paths "$ROOT".pkg-paths "$ROOT".nautilus-sorted "$ROOT".owners "$ROOT".shlibdeps.log
echo "Built: $DEB"
