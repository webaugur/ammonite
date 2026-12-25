#!/usr/bin/env bash
# Build ammonite-snapshot (Architecture: amd64): minimal Rust ZFS snapshot manager
# that replaces sanoid (and its Perl dependency chain) for Time Slider snapshots.
# Usage: packaging/build-ammonite-snapshot.sh [outdir]
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/snapshot"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-snapshot
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"
RUN_BUILD="${RUN_BUILD:-/home/user/Documents/IndianaDell/bin/run-build}"

if [ -x "$RUN_BUILD" ]; then
  "$RUN_BUILD" -- cargo build --manifest-path "$SRC/Cargo.toml" --release --locked --offline
else
  cargo build --manifest-path "$SRC/Cargo.toml" --release --locked --offline
fi

BIN="$SRC/target/release/ammonite-snapshot"
[ -x "$BIN" ] || { echo "ERROR: release binary missing: $BIN" >&2; exit 1; }

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/sbin" \
  "$ROOT/usr/lib/systemd/system" \
  "$ROOT/etc/ammonite" \
  "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$BIN" "$ROOT/usr/sbin/ammonite-snapshot"
strip --strip-unneeded "$ROOT/usr/sbin/ammonite-snapshot" 2>/dev/null || true
install -m 644 "$SRC/systemd/ammonite-snapshot.service" "$ROOT/usr/lib/systemd/system/ammonite-snapshot.service"
install -m 644 "$SRC/systemd/ammonite-snapshot.timer" "$ROOT/usr/lib/systemd/system/ammonite-snapshot.timer"
install -m 644 "$SRC/snapshot.conf" "$ROOT/etc/ammonite/snapshot.conf"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"
cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"

echo /etc/ammonite/snapshot.conf > "$ROOT/DEBIAN/conffiles"

cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Initial release: minimal Rust ZFS snapshot manager replacing sanoid.
    Creates and prunes sanoid-compatible autosnap_YYYY-MM-DD_HH:MM:SS_<tier>
    (UTC) snapshots, reads /etc/ammonite/snapshot.conf (sanoid.conf syntax,
    falling back to /etc/sanoid/sanoid.conf), ships ammonite-snapshot.service
    and ammonite-snapshot.timer (every 15 minutes). No Perl, no cron.
    Conflicts with and replaces sanoid.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
  if command -v systemctl >/dev/null 2>&1; then
    systemctl enable ammonite-snapshot.timer >/dev/null 2>&1 || true
    if [ -d /run/systemd/system ]; then
      systemctl daemon-reload >/dev/null 2>&1 || true
    fi
  fi
fi
exit 0
EOS
cat > "$ROOT/DEBIAN/prerm" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "remove" ] && command -v systemctl >/dev/null 2>&1; then
  systemctl disable ammonite-snapshot.timer >/dev/null 2>&1 || true
fi
exit 0
EOS
cat > "$ROOT/DEBIAN/postrm" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
  if [ -d /run/systemd/system ]; then
    systemctl daemon-reload >/dev/null 2>&1 || true
  fi
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/prerm" "$ROOT/DEBIAN/postrm"
sh -n "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/prerm" "$ROOT/DEBIAN/postrm"

SHLIBS="libc6, libgcc-s1"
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
  if ( cd "$TMPD" && dpkg-shlibdeps -O "$ROOT/usr/sbin/ammonite-snapshot" > "$TMPD/substvars" 2>/dev/null ); then
    VAL="$(sed -n 's/^shlibs:Depends=//p' "$TMPD/substvars")"
    [ -n "$VAL" ] && SHLIBS="$VAL"
  fi
  rm -rf "$TMPD"
fi

find "$ROOT/usr" "$ROOT/etc" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END{print s}')"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: amd64
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: $SHLIBS, zfsutils-linux, systemd
Conflicts: sanoid
Replaces: sanoid
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Minimal Rust ZFS snapshot manager for Ammonite OS
 Policy-driven ZFS snapshot manager that replaces sanoid for Ammonite Time
 Slider rolling snapshots without Perl or cron. Creates and prunes snapshots
 named autosnap_YYYY-MM-DD_HH:MM:SS_<tier> (UTC), the same names sanoid uses,
 so ammonite-time-slider keeps finding them. Reads
 /etc/ammonite/snapshot.conf (sanoid.conf syntax) and falls back to
 /etc/sanoid/sanoid.conf when the new file lists no datasets. Only autosnap_*
 snapshots are managed; beadm, nanny, ZFSBootMenu and manual snapshots are
 never touched. Runs from ammonite-snapshot.timer every 15 minutes.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_amd64.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
