#!/bin/bash
# Build ammonite-lang-chr_<version>_all.deb from po/*.po
set -euo pipefail

cd "$(dirname "$0")"
PKG=ammonite-lang-chr
VERSION=$(sed -n 's/^Version: //p' debian/control)
STAGE=build/${PKG}_${VERSION}_all
OUT=dist

rm -rf build
mkdir -p "$STAGE/DEBIAN" "$STAGE/usr/share/locale-langpack/chr/LC_MESSAGES" \
         "$STAGE/usr/share/doc/$PKG" "$OUT"

for po in po/*.po; do
  domain=$(basename "$po" .po)
  msgfmt --check --check-format -o "$STAGE/usr/share/locale-langpack/chr/LC_MESSAGES/$domain.mo" "$po"
done

install -m 644 debian/control "$STAGE/DEBIAN/control"
install -m 755 debian/postinst "$STAGE/DEBIAN/postinst"
INSTALLED_KB=$(du -ks "$STAGE/usr" | cut -f1)
echo "Installed-Size: $INSTALLED_KB" >> "$STAGE/DEBIAN/control"

cat > "$STAGE/usr/share/doc/$PKG/copyright" <<'COPY'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: ammonite-lang-chr

Files: *
Copyright: 2026 David L Norris / Ammonite
License: GPL-3+
COPY

find "$STAGE" -type d -exec chmod 755 {} +
find "$STAGE/usr" -type f -exec chmod 644 {} +

dpkg-deb --root-owner-group --build "$STAGE" "$OUT/${PKG}_${VERSION}_all.deb"
