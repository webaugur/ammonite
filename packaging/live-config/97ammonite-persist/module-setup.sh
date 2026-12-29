#!/bin/bash
# dracut module 97ammonite-persist (ammonite-live-config, webaugur/ammonite#77).
# Growable persistent overlay for the Ammonite Live USB image.
# Only included when asked for (dracut --add ammonite-persist), and only active on
# a live boot with ammonite.persist=1.

check() {
    require_binaries systemd-repart e2fsck resize2fs dumpe2fs blkid || return 1
    [[ $hostonly ]] && return 1
    return 255
}

depends() {
    echo dmsquash-live overlayfs initqueue
    return 0
}

installkernel() {
    hostonly='' instmods ext4 overlay
    return 0
}

install() {
    inst_multiple systemd-repart e2fsck resize2fs dumpe2fs blkid partx \
        mount umount mkdir chmod ln rm readlink sed grep cat modprobe udevadm
    inst_multiple -o /etc/e2fsck.conf /etc/mke2fs.conf
    inst_simple "$moddir/10-persistence.conf" /etc/ammonite-persist/repart.d/10-persistence.conf
    inst_hook pre-udev 40 "$moddir/ammonite-persist-genrules.sh"
    inst_script "$moddir/ammonite-persist.sh" /sbin/ammonite-persist
    return 0
}
