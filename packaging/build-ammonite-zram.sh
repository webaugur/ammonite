#!/usr/bin/env bash
# Build ammonite-zram (Architecture: all): dynamic zram compressed swap for
# Ammonite OS (75% of RAM rounded to GiB, clamped 2..32 GiB, zstd/lz4, prio 100).
# See webaugur/ammonite issue #47.
#
# Usage: packaging/build-ammonite-zram.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/zram"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-zram
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

sh -n "$SRC/ammonite-zram-setup"

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/sbin" \
  "$ROOT/usr/lib/systemd/system" \
  "$ROOT/etc/sysctl.d" \
  "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$SRC/ammonite-zram-setup" "$ROOT/usr/sbin/ammonite-zram-setup"
install -m 644 "$SRC/zram-swap.service" "$ROOT/usr/lib/systemd/system/zram-swap.service"
install -m 644 "$SRC/60-zram.conf" "$ROOT/etc/sysctl.d/60-zram.conf"

cat > "$ROOT/DEBIAN/conffiles" <<'EOCF'
/etc/sysctl.d/60-zram.conf
EOCF

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Initial release: package dynamic zram compressed swap (ammonite-zram-setup,
    zram-swap.service, /etc/sysctl.d/60-zram.conf) out of the Live ISO build
    scripts (webaugur/ammonite#47).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  if command -v systemctl >/dev/null 2>&1; then
    systemctl enable zram-swap.service >/dev/null 2>&1 || true
    if [ -d /run/systemd/system ]; then
      systemctl daemon-reload >/dev/null 2>&1 || true
      if [ -x /usr/lib/systemd/systemd-sysctl ] && [ -e /etc/sysctl.d/60-zram.conf ]; then
        /usr/lib/systemd/systemd-sysctl /etc/sysctl.d/60-zram.conf >/dev/null 2>&1 || true
      fi
    fi
  fi
  if [ -f /etc/systemd/system/zram-swap.service ] && ! dpkg-query -S /etc/systemd/system/zram-swap.service >/dev/null 2>&1; then
    echo "ammonite-zram: note: local /etc/systemd/system/zram-swap.service overrides the packaged unit in /usr/lib/systemd/system/zram-swap.service."
  fi
fi
exit 0
EOS

cat > "$ROOT/DEBIAN/postrm" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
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
Depends: kmod, util-linux
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Dynamic zram compressed swap for Ammonite OS
 Configures a single zram0 compressed swap device at boot sized to 75% of
 MemTotal (rounded to GiB, clamped 2..32 GiB), using zstd when available
 (falling back to lz4) at swap priority 100, together with sysctl tuning
 (vm.swappiness=100, vm.page-cluster=0).
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
