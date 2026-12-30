#!/usr/bin/env bash
# Build ammonite-uki (Architecture: all): the direct-EFI UKI builder and its kernel/initramfs hooks.
# Before this package, ammonite-install copied setup-efi-uki.sh to /usr/local/sbin/ammonite-uki and wrote
# the hooks itself, so no package owned them and fixes never reached installed machines (issue #110).
# Usage: packaging/build-uki-deb.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/packaging/installer"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-uki
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

bash -n "$SRC/setup-efi-uki.sh"
rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/sbin" "$ROOT/etc/kernel/postinst.d" "$ROOT/etc/initramfs/post-update.d" "$ROOT/usr/share/doc/$PKG"

install -m 0755 "$SRC/setup-efi-uki.sh" "$ROOT/usr/sbin/ammonite-uki"
for h in etc/kernel/postinst.d/zz-ammonite-uki etc/initramfs/post-update.d/zz-ammonite-uki; do
  cat > "$ROOT/$h" <<'HOOK'
#!/bin/sh
# ammonite-uki: rebuild the direct-EFI UKI after kernel/initramfs updates.
# A failure here must not fail the kernel/initramfs update.
uki=/usr/sbin/ammonite-uki
[ -x "$uki" ] || uki=/usr/local/sbin/ammonite-uki
[ -x "$uki" ] || exit 0
"$uki" --build-only --quiet || echo "ammonite-uki: UKI rebuild failed; run: sudo ammonite-uki --build-only" >&2
exit 0
HOOK
  chmod 0755 "$ROOT/$h"
done
printf '%s\n' /etc/kernel/postinst.d/zz-ammonite-uki /etc/initramfs/post-update.d/zz-ammonite-uki > "$ROOT/DEBIAN/conffiles"

# The installer and earlier setup-efi-uki.sh runs wrote these hooks without any package owning them.
# Move unowned copies aside before unpack so dpkg installs the packaged hooks without a conffile prompt.
cat > "$ROOT/DEBIAN/preinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = install ] || [ "$1" = upgrade ]; then
  for f in /etc/kernel/postinst.d/zz-ammonite-uki /etc/initramfs/post-update.d/zz-ammonite-uki; do
    if [ -f "$f" ] && [ ! -L "$f" ] && ! dpkg-query -S "$f" >/dev/null 2>&1; then
      mv -f "$f" "$f.ammonite-uki-pre-package"
    fi
  done
fi
exit 0
EOF

# /usr/local/sbin/ammonite-uki is what ammonite-initramfs and the old hooks call. Point an unpackaged
# regular-file copy there at the packaged /usr/sbin/ammonite-uki.
cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
  old=/usr/local/sbin/ammonite-uki
  if [ -f "$old" ] && [ ! -L "$old" ] && ! dpkg-query -S "$old" >/dev/null 2>&1; then
    ln -sfn /usr/sbin/ammonite-uki "$old"
  fi
  rm -f /etc/kernel/postinst.d/zz-ammonite-uki.ammonite-uki-pre-package /etc/initramfs/post-update.d/zz-ammonite-uki.ammonite-uki-pre-package
fi
exit 0
EOF
chmod 0755 "$ROOT/DEBIAN/preinst" "$ROOT/DEBIAN/postinst"

cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * Package the direct-EFI UKI builder as /usr/sbin/ammonite-uki with its
    kernel and initramfs hooks, so fixes reach installed machines via apt.
  * When the EFI system partition is too small for a new UKI, drop the
    rollback copy ammonite-previous.efi with a warning and continue
    (webaugur/ammonite#110).

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )
SIZE="$(du -ks "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END{print s}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: systemd-ukify, systemd-boot-efi, efibootmgr
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Ammonite direct-EFI Unified Kernel Image builder
 Builds /boot/efi/EFI/Linux/ammonite-current.efi (and keeps the previous one
 as ammonite-previous.efi) so UEFI firmware boots Linux directly, without GRUB.
 Kernel and initramfs hooks rebuild the UKI after updates.
EOC

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
