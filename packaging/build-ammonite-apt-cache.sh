#!/usr/bin/env bash
# Build ammonite-apt-cache (LAN cache server) and ammonite-apt-proxy (client).
# Usage: packaging/build-ammonite-apt-cache.sh [outdir]
set -euo pipefail
umask 022

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/ammonite-apt-cache.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$OUT"

finish() {
  local pkg="$1" depends="$2" short="$3" long="$4"
  local root="$TMP/$pkg"
  mkdir -p "$root/DEBIAN" "$root/usr/share/doc/$pkg"
  chmod 755 "$root" "$root/DEBIAN"
  install -m 644 "$REPO/LICENSE" "$root/usr/share/doc/$pkg/copyright"
  install -m 644 "$REPO/packaging/apt-cache/README.md" "$root/usr/share/doc/$pkg/README.md"
  cat > "$root/usr/share/doc/$pkg/changelog.Debian" <<EOC
$pkg ($DEBVER) stable; urgency=medium

  * Initial release: LAN APT cache with Avahi auto-discovery, restricted to
    private IPv4 addresses (webaugur/ammonite#65).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
  gzip -9n -f "$root/usr/share/doc/$pkg/changelog.Debian"
  find "$root/usr" "$root/etc" -type d -exec chmod 755 {} +
  (cd "$root" && find etc -type f | sed 's|^|/|' | LC_ALL=C sort > DEBIAN/conffiles)
  (cd "$root" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums)
  local size
  size="$(du -ks "$root/usr" "$root/etc" | awk '{s+=$1} END{print s}')"
  cat > "$root/DEBIAN/control" <<EOC
Package: $pkg
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $size
Depends: $depends
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: $short
 $long
EOC
  local deb="$OUT/${pkg}_${DEBVER}_all.deb"
  SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
    dpkg-deb --root-owner-group -Zxz --build "$root" "$deb" >/dev/null
  echo "Built: $deb"
}

S="$TMP/ammonite-apt-cache"
mkdir -p "$S/DEBIAN" "$S/etc/apt-cacher-ng" "$S/etc/avahi/services"
install -m 644 "$REPO/packaging/apt-cache/zz_ammonite.conf" "$S/etc/apt-cacher-ng/zz_ammonite.conf"
install -m 644 "$REPO/packaging/apt-cache/apt-cacher-ng.service" "$S/etc/avahi/services/apt-cacher-ng.service"
for script in postinst postrm; do
  install -m 755 "$REPO/packaging/apt-cache/$script" "$S/DEBIAN/$script"
  sh -n "$S/DEBIAN/$script"
done
finish ammonite-apt-cache "apt-cacher-ng, avahi-daemon" \
  "LAN APT cache server advertised over Avahi" \
  "Runs apt-cacher-ng on port 3142 and advertises _apt_proxy._tcp on the local network. Install only on the machine that should serve the cache."

C="$TMP/ammonite-apt-proxy"
mkdir -p "$C/DEBIAN" "$C/etc/apt/apt.conf.d" "$C/usr/lib/ammonite-apt-proxy"
install -m 644 "$REPO/packaging/apt-proxy/00ammonite-apt-proxy" "$C/etc/apt/apt.conf.d/00ammonite-apt-proxy"
install -m 755 "$REPO/packaging/apt-proxy/detect" "$C/usr/lib/ammonite-apt-proxy/detect"
finish ammonite-apt-proxy "avahi-utils, python3, iproute2" \
  "Automatic discovery of a local LAN APT cache" \
  "Discovers an APT cache over Avahi and uses it only on a private RFC 1918 IPv4 address. Falls back to direct downloads when no cache is available."
