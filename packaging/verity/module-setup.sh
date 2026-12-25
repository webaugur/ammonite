#!/bin/bash
# dracut module 95ammonite-verity (ammonite-verity):
# Fail-closed SHA-256 dm-verity verification for the Ammonite Live ISO squashfs.
# Runs only when live media + verity parameters (or an embedded /conf/ammonite-verity.roothash)
# are present; safe no-op on normal ZFS/ext4 installed systems.

check() {
    require_binaries veritysetup dmsetup losetup blkid || return 1
    # Never auto-include on host-only installed desktop images;
    # explicitly include with: dracut --add ammonite-verity
    [[ $hostonly ]] && return 1
    return 255
}

depends() {
    echo dmsquash-live dm fs-lib initqueue
    return 0
}

installkernel() {
    local m
    for m in dm-verity dm-mod loop squashfs iso9660 sha256_generic sha256 sha256-ssse3 sha256_x86_64; do
        [ -n "$(modinfo -k "$kernel" -F filename "$m" 2>/dev/null)" ] || continue
        hostonly='' instmods "$m"
    done
    return 0
}

install() {
    inst_multiple veritysetup dmsetup losetup blkid mount umount mkdir grep sed tr
    inst_hook cmdline 35 "$moddir/parse-ammonite-verity.sh"
    inst_hook pre-udev 35 "$moddir/ammonite-verity-genrules.sh"
    inst_script "$moddir/ammonite-verity-live-root.sh" "/sbin/ammonite-verity-live-root"
    if [ -r "${dracutsysrootdir-}/conf/ammonite-verity.roothash" ]; then
        inst_simple /conf/ammonite-verity.roothash /conf/ammonite-verity.roothash
    fi
    return 0
}
