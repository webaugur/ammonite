#!/usr/bin/env bash
# Build ammonite-dtrace-kit (Architecture: all): DTrace-style Linux eBPF
# tracing front-end (dtrace-kit) and 7 bpftrace scripts under
# /usr/share/indiana-dtrace/. See webaugur/ammonite#46.
# Usage: packaging/build-ammonite-dtrace-kit.sh [outdir]
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/dtrace-kit"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-dtrace-kit
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

bash -n "$SRC/dtrace-kit"
nbt="$(find "$SRC" -maxdepth 1 -name '*.bt' | wc -l)"
[ "$nbt" -eq 7 ] || { echo "ERROR: expected 7 .bt scripts in $SRC, found $nbt" >&2; exit 1; }

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN"   "$ROOT/usr/sbin"   "$ROOT/usr/bin"   "$ROOT/usr/share/indiana-dtrace"   "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$SRC/dtrace-kit" "$ROOT/usr/sbin/dtrace-kit"
ln -s ../sbin/dtrace-kit "$ROOT/usr/bin/dtrace-kit"
install -m 644 "$SRC"/*.bt "$ROOT/usr/share/indiana-dtrace/"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Initial Debian package: ships /usr/sbin/dtrace-kit, /usr/bin/dtrace-kit
    symlink, and 7 bpftrace scripts under /usr/share/indiana-dtrace/
    (webaugur/ammonite#46).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )
SIZE="$(du -ks "$ROOT/usr" | cut -f1)"

cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: bpftrace, bpfcc-tools, strace
Recommends: bpftool
Section: devel
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: DTrace-style eBPF/bpftrace toolkit for Ammonite OS
 Wraps Linux bpftrace, bpfcc-tools, and strace behind Solaris/DTrace-style
 subcommands and ships 7 custom ZFS/I/O/syscall bpftrace scripts under
 /usr/share/indiana-dtrace/.
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}"   dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
