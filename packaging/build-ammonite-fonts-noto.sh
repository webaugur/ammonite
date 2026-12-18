#!/usr/bin/env bash
# Build ammonite-fonts-noto (Architecture: all): Noto as the default font for
# all languages, plus US English, Canadian French, German and Cherokee as
# default input sources / locales.
#
# ammonite-shell-all stays a pure metapackage; it Depends on this package.
#
# Ships:
#   /usr/share/fontconfig/conf.avail/99-zz-ammonite-noto.conf
#     + symlink /etc/fonts/conf.d/99-zz-ammonite-noto.conf
#     (99-zz- sorts after every other 99-* file, so nothing later overrides it)
#   /usr/share/glib-2.0/schemas/90_ammonite-fonts.gschema.override
# postinst: glib-compile-schemas, fc-cache -f, enable en_US.UTF-8, fr_CA.UTF-8,
#   de_DE.UTF-8 and chr_US UTF-8 in /etc/locale.gen, locale-gen --keep-existing.
#   /etc/default/locale is never touched.
#
# Usage: packaging/build-ammonite-fonts-noto.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/fonts-noto"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-fonts-noto
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

DEPENDS=(
  "fontconfig"
  "fonts-noto-core"
  "fonts-noto-mono"
  "fonts-noto-ui-core"
  "fonts-noto-color-emoji"
  "fonts-noto-cjk"
  "locales"
  "ibus"
  "ibus-m17n"
  "m17n-db"
  "xkb-data"
  "language-pack-en"
  "language-pack-fr"
  "language-pack-de"
  "language-pack-gnome-en"
  "language-pack-gnome-fr"
  "language-pack-gnome-de"
  "dconf-gsettings-backend | gsettings-backend"
)
DEPENDS_LINE="$(printf '%s\n' "${DEPENDS[@]}" | paste -sd, - | sed 's/,/, /g')"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/share/doc/$PKG" \
  "$ROOT/usr/share/fontconfig/conf.avail" \
  "$ROOT/etc/fonts/conf.d" \
  "$ROOT/usr/share/glib-2.0/schemas"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 644 "$SRC/99-zz-ammonite-noto.conf" "$ROOT/usr/share/fontconfig/conf.avail/99-zz-ammonite-noto.conf"
ln -s ../../../usr/share/fontconfig/conf.avail/99-zz-ammonite-noto.conf \
  "$ROOT/etc/fonts/conf.d/99-zz-ammonite-noto.conf"
install -m 644 "$SRC/90_ammonite-fonts.gschema.override" \
  "$ROOT/usr/share/glib-2.0/schemas/90_ammonite-fonts.gschema.override"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Noto as the default font for all languages (fontconfig + GNOME interface
    font defaults), with Noto Sans Cherokee for Cherokee text.
  * US English, Canadian French, German and Cherokee as default input
    sources; generates en_US.UTF-8, fr_CA.UTF-8, de_DE.UTF-8 and chr_US.UTF-8
    without changing the default system locale.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e

# Enable one locale line in /etc/locale.gen. $1 is the locale (dots escaped
# for regex), $2 the charmap, as written in /etc/locale.gen
# (e.g. 'chr_US' 'UTF-8', 'fr_CA\.UTF-8' 'UTF-8').
enable_locale() {
  loc="$1"; map="$2"; f=/etc/locale.gen
  [ -f "$f" ] || return 0
  if grep -Eq "^[[:space:]]*$loc[[:space:]]+$map[[:space:]]*$" "$f"; then
    return 0   # already enabled
  fi
  if grep -Eq "^[[:space:]]*#[[:space:]]*$loc[[:space:]]+$map[[:space:]]*$" "$f"; then
    sed -i -E "s/^[[:space:]]*#[[:space:]]*($loc[[:space:]]+$map)[[:space:]]*$/\1/" "$f"
  else
    printf '%s %s\n' "$(printf '%s' "$loc" | sed 's/\\//g')" "$map" >> "$f"
  fi
}

if [ "$1" = "configure" ]; then
  if command -v glib-compile-schemas >/dev/null 2>&1; then
    glib-compile-schemas /usr/share/glib-2.0/schemas || true
  fi
  if command -v fc-cache >/dev/null 2>&1; then
    fc-cache -f || true
  fi
  if [ -f /etc/locale.gen ]; then
    cp -p /etc/locale.gen /etc/locale.gen.ammonite-fonts-noto.bak 2>/dev/null || true
    enable_locale 'en_US\.UTF-8' 'UTF-8'
    enable_locale 'fr_CA\.UTF-8' 'UTF-8'
    enable_locale 'de_DE\.UTF-8' 'UTF-8'
    enable_locale 'chr_US' 'UTF-8'
    if command -v locale-gen >/dev/null 2>&1; then
      locale-gen --keep-existing || locale-gen || true
    fi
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
  if command -v fc-cache >/dev/null 2>&1; then
    fc-cache -f || true
  fi
fi
# Generated locales are left in place on purpose.
exit 0
EOF
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"

find "$ROOT/usr" "$ROOT/etc" -type d -exec chmod 755 {} +
find "$ROOT/usr" -type f -exec chmod 644 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END{print s}')"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: $DEPENDS_LINE
Section: fonts
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Noto default fonts and US/Canadian French/German/Cherokee input for Ammonite
 Makes Noto the default system font for all languages: fontconfig prefers
 Noto Sans, Noto Serif and Noto Sans Mono for the generic families (keeping
 the script-specific Noto faces for CJK, Arabic, Indic, ...), uses
 Noto Sans Cherokee for Cherokee text, and sets the GNOME interface,
 document and monospace font defaults to Noto.
 .
 Makes US English, Canadian French (XKB "ca"), German and Cherokee
 (XKB "us+chr") the default input sources, so the GNOME Shell top-panel
 input switcher is shown, and generates the en_US.UTF-8, fr_CA.UTF-8,
 de_DE.UTF-8 and chr_US.UTF-8 locales without changing the default locale.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
