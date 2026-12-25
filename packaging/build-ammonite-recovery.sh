#!/usr/bin/env bash
# Build ammonite-recovery (Architecture: amd64): Rust + egui graphical universal
# recovery root and ZFS snapshot selector (webaugur/ammonite#41).
# Usage: packaging/build-ammonite-recovery.sh [outdir]
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/recovery"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-recovery
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"
RUN_BUILD="${RUN_BUILD:-/home/user/Documents/IndianaDell/bin/run-build}"

if [ -x "$RUN_BUILD" ]; then
  "$RUN_BUILD" -- cargo build --manifest-path "$SRC/Cargo.toml" --release
else
  cargo build --manifest-path "$SRC/Cargo.toml" --release
fi

BIN="$SRC/target/release/ammonite-recovery"
[ -x "$BIN" ] || { echo "ERROR: release binary missing: $BIN" >&2; exit 1; }

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/bin" \
  "$ROOT/usr/share/applications" \
  "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$BIN" "$ROOT/usr/bin/ammonite-recovery"
strip --strip-unneeded "$ROOT/usr/bin/ammonite-recovery" 2>/dev/null || true
install -m 644 "$SRC/ammonite-recovery.desktop" "$ROOT/usr/share/applications/ammonite-recovery.desktop"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"
cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"

cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Initial release: Rust + egui graphical universal recovery root and ZFS
    snapshot selector with kexec boot, ZFS snapshot clone/promote, read-only
    default mount, and Live ISO kernel fallback (webaugur/ammonite#41).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

SHLIBS="libc6, libgcc-s1, libgl1, libxkbcommon0"
if command -v dpkg-shlibdeps >/dev/null 2>&1; then
  TMPD="$(mktemp -d)"
  mkdir -p "$TMPD/debian"
  cat > "$TMPD/debian/control" <<CTRL
Source: $PKG
Section: admin
Priority: optional
Maintainer: David L Norris <dave@webaugur.com>

Package: $PKG
Architecture: amd64
Description: placeholder
CTRL
  if ( cd "$TMPD" && dpkg-shlibdeps -O "$ROOT/usr/bin/ammonite-recovery" > "$TMPD/substvars" 2>/dev/null ); then
    VAL="$(sed -n 's/^shlibs:Depends=//p' "$TMPD/substvars")"
    [ -n "$VAL" ] && SHLIBS="$VAL"
  fi
  rm -rf "$TMPD"
fi

find "$ROOT/usr" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | cut -f1)"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: amd64
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: $SHLIBS, util-linux
Recommends: zfsutils-linux, kexec-tools, cryptsetup-bin, lvm2, mdadm, efibootmgr
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Graphical universal recovery root and ZFS snapshot selector
 Rust + egui recovery tool for Ammonite OS Live media and installed systems.
 Discovers ZFS pools, boot environments, snapshots, and Linux roots (ext4,
 btrfs, xfs, LUKS, LVM, mdraid), and supports modal-confirmed kexec boot
 (with Live ISO kernel fallback), ZFS snapshot cloning/promotion, and
 read-only-by-default recovery mounts.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_amd64.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
