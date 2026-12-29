#!/usr/bin/env bash
# Build ammonite-recovery (Architecture: amd64): Rust + egui graphical universal
# recovery root and ZFS snapshot selector, validated root helper, ZFS userspace
# autoload config, Live desktop icon, and disk recovery/formatting toolkit
# (webaugur/ammonite#41, webaugur/ammonite#52).
# Usage: packaging/build-ammonite-recovery.sh [outdir]
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/recovery"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-recovery
DEBVER="${AMMONITE_DEBVER:-0.1.4-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"
RUN_BUILD="${RUN_BUILD:-/home/user/Documents/IndianaDell/bin/run-build}"

if [ -x "$RUN_BUILD" ]; then
  "$RUN_BUILD" -- cargo build --manifest-path "$SRC/Cargo.toml" --release
else
  cargo build --manifest-path "$SRC/Cargo.toml" --release
fi

BIN="$SRC/target/release/ammonite-recovery"
HELPER="$SRC/target/release/ammonite-recovery-helper"
ICON="$SRC/ammonite-recovery.png"
[ -x "$BIN" ] || { echo "ERROR: release binary missing: $BIN" >&2; exit 1; }
[ -x "$HELPER" ] || { echo "ERROR: release helper missing: $HELPER" >&2; exit 1; }
[ -f "$ICON" ] || { echo "ERROR: icon missing: $ICON" >&2; exit 1; }

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
  "$ROOT/usr/bin" \
  "$ROOT/usr/libexec" \
  "$ROOT/usr/share/applications" \
  "$ROOT/usr/share/pixmaps" \
  "$ROOT/usr/share/doc/$PKG" \
  "$ROOT/etc/skel/Desktop" \
  "$ROOT/etc/modules-load.d"
chmod 755 "$ROOT" "$ROOT/DEBIAN"

install -m 755 "$BIN" "$ROOT/usr/bin/ammonite-recovery"
install -m 755 "$HELPER" "$ROOT/usr/libexec/ammonite-recovery-helper"
strip --strip-unneeded "$ROOT/usr/bin/ammonite-recovery" "$ROOT/usr/libexec/ammonite-recovery-helper" 2>/dev/null || true
install -m 644 "$ICON" "$ROOT/usr/share/pixmaps/ammonite-recovery.png"
install -m 644 "$SRC/ammonite-recovery.desktop" "$ROOT/usr/share/applications/ammonite-recovery.desktop"
install -m 755 "$SRC/ammonite-recovery.desktop" "$ROOT/etc/skel/Desktop/Ammonite Recovery.desktop"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"
cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"

cat > "$ROOT/etc/modules-load.d/zfs.conf" <<'EOF'
# Ensure zfs.ko is loaded in userspace without auto-importing host pools
# (webaugur/ammonite#52).
zfs
EOF
chmod 644 "$ROOT/etc/modules-load.d/zfs.conf"

cat > "$ROOT/DEBIAN/conffiles" <<'EOF'
/etc/modules-load.d/zfs.conf
EOF

cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Remove the Dark/Light button from the top bar and follow the system
    light/dark setting live: read org.freedesktop.appearance color-scheme
    from the XDG desktop portal and react to its SettingChanged signal,
    falling back to gsettings org.gnome.desktop.interface color-scheme
    (polled) and finally to the previous dark default
    (webaugur/ammonite#76).

  * Keep GUI running as normal Wayland user and delegate hardware/ZFS/mount/
    kexec operations to validated /usr/libexec/ammonite-recovery-helper via
    sudo -n (Live ISO) with pkexec fallback (installed desktops).
  * Widen volume discovery to include vfat/EFI, ntfs, exfat, hfsplus,
    iso9660, and zfs_member partitions alongside ZFS pools and Linux roots.
  * Ship /etc/modules-load.d/zfs.conf so zfs.ko loads in userspace without
    auto-importing host pools.
  * Ship /usr/share/pixmaps/ammonite-recovery.png and trusted Live desktop
    launcher /etc/skel/Desktop/Ammonite Recovery.desktop.
  * Pull in the disk recovery and formatting toolkit (gparted, gnome-disks,
    testdisk/photorec, gddrescue, gdisk, parted, dosfstools, ntfs-3g,
    exfatprogs, btrfs-progs, xfsprogs, f2fs-tools, cryptsetup, lvm2, mdadm,
    nvme-cli, hdparm, dmidecode, efibootmgr, smartmontools, chntpw,
    kexec-tools, zfsutils-linux) (webaugur/ammonite#52).
  * Add firmware flashing, hardware diagnostics, benchmarks, and SAS/SCSI
    tools: fwupd, flashrom, efivar, mokutil, sbsigntool, tpm2-tools,
    pciutils, usbutils, lshw, lm-sensors, memtester, stress-ng, ipmitool,
    fio, iperf3, sysbench, ioping, lsscsi, sg3-utils, ledmon.
  * Make each ZFS pool under ZFS POOLS & BOOT ENVIRONMENTS a selectable card
    with Import Read-Only (zpool import -f -N -R /mnt/ammonite-recovery -o
    readonly=on), Import Read-Write, and Export Pool actions that re-run
    discovery afterwards, so boot environments on unimported pools become
    visible on Live USB; helper zpool-import now always passes -f (hostid
    mismatch) and accepts --readonly. Add a "Select <pool> Pool" jump button
    on zfs_member volume details and say "volume(s)" in the discovery log
    (webaugur/ammonite#53).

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
  if ( cd "$TMPD" && dpkg-shlibdeps -O "$ROOT/usr/bin/ammonite-recovery" "$ROOT/usr/libexec/ammonite-recovery-helper" > "$TMPD/substvars" 2>/dev/null ); then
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
Depends: $SHLIBS, util-linux, zfsutils-linux, kexec-tools, gparted, gnome-disk-utility, testdisk, gddrescue, gdisk, parted, dosfstools, ntfs-3g, exfatprogs, btrfs-progs, xfsprogs, f2fs-tools, cryptsetup, lvm2, mdadm, nvme-cli, hdparm, dmidecode, efibootmgr, smartmontools, chntpw, fwupd, flashrom, efivar, mokutil, sbsigntool, tpm2-tools, pciutils, usbutils, lshw, lm-sensors, memtester, stress-ng, ipmitool, fio, iperf3, sysbench, ioping, lsscsi, sg3-utils, ledmon
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Graphical universal recovery root, ZFS snapshot selector, and disk recovery toolkit
 Rust + egui recovery tool for Ammonite OS Live media and installed systems.
 Discovers imported and unimported ZFS pools, boot environments, snapshots,
 Linux roots, and EFI/FAT/NTFS/exFAT/HFS+/ISO volumes via a validated root
 helper while keeping the GUI on Wayland, and pulls in disk recovery and
 formatting tools (GParted, GNOME Disks, TestDisk/PhotoRec, GNU ddrescue,
 gdisk, parted, filesystem utilities, LUKS/LVM/mdraid, SMART/NVMe tools),
 plus firmware flashing (fwupd, flashrom), Secure Boot/TPM tools, hardware
 diagnostics, simple benchmarks, and SAS/SCSI tools (lsscsi, sg3-utils, ledmon).
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_amd64.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
