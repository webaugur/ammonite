#!/bin/bash
# dracut module 80ammonite-initramfs (ammonite-initramfs): early, safe hardware preload for the boot splash.
# Lower module number than 90ammonite-splash, so this module is processed first.
# webaugur/ammonite epic: Ammonite initramfs early hardware preload.
#
# Allowlist only: ALSA core helpers (snd-seq, so alsa-base.conf's "install snd ... modprobe snd-seq"
# no longer fails with retcode 1), HDA + USB audio drivers/codecs, and PCI display (DRM) drivers.
# NEVER included or loaded here: PERC/RAID/HBA/storage/ZFS drivers (mpt3sas, mpt2sas, megaraid_sas,
# ahci, nvme, zfs, spl, md_*, dm_*, scsi_*). Those keep their normal kernel/udev schedule.
#
# Optional overrides in /etc/default/ammonite-initramfs:
#   AMMONITE_INITRAMFS_PRELOAD=yes|no        (default yes)
#   AMMONITE_INITRAMFS_AUDIO_MODULES="..."   extra ALSA modules to include and preload
#   AMMONITE_INITRAMFS_DRM_MODULES="..."     extra DRM modules to include and preload

AMMONITE_INITRAMFS_AUDIO_BASE="snd-seq snd-seq-midi snd-seq-midi-event snd-seq-dummy snd-hda-intel snd-usb-audio
 snd-hda-codec-generic snd-hda-codec-hdmi snd-hda-codec-atihdmi snd-hda-codec-intelhdmi snd-hda-codec-realtek-lib snd-hda-codec-alc269
 snd-hda-codec-conexant snd-hda-codec-idt snd-hda-codec-via snd-hda-codec-analog snd-hda-scodec-component snd-intel-dspcfg
 snd-intel8x0 snd-ens1371 snd-hda-codec-nvhdmi snd-hda-codec-simplehdmi snd-hda-codec-realtek snd-hda-codec-alc662
 snd-hda-codec-alc882 snd-hda-codec-alc880 snd-hda-codec-alc260 snd-hda-codec-alc262 snd-hda-codec-alc268 snd-hda-codec-alc861
 snd-hda-codec-alc861vd snd-hda-codec-alc680 snd-hda-codec-ca0132 snd-hda-codec-cirrus snd-hda-codec-cs420x snd-hda-codec-cs8409
 snd-hda-codec-senarytech snd-seq-device"

AMMONITE_INITRAMFS_DRM_BASE="amdgpu i915 xe nouveau radeon virtio_gpu bochs qxl"
AMMONITE_INITRAMFS_HID_BASE="xhci-pci ehci-pci usbhid hid-generic"

_ammonite_initramfs_conf() {
    AMMONITE_INITRAMFS_PRELOAD=yes
    # Existing installer and user settings in /etc/default/ammonite-splash remain valid (#40).
    if [ -r "${dracutsysrootdir-}/etc/default/ammonite-splash" ]; then
        . "${dracutsysrootdir-}/etc/default/ammonite-splash"
    fi
    if [ -r "${dracutsysrootdir-}/etc/default/ammonite-initramfs" ]; then
        . "${dracutsysrootdir-}/etc/default/ammonite-initramfs"
    fi
    return 0
}

check() {
    return 0
}

depends() {
    echo systemd
    return 0
}

installkernel() {
    local m audio
    _ammonite_initramfs_conf
    audio="$AMMONITE_INITRAMFS_AUDIO_BASE"
    [ "${AMMONITE_SPLASH_SOUND_COMMON:-yes}" = yes ] || audio="snd-seq snd-seq-device"
    for m in $audio ${AMMONITE_INITRAMFS_AUDIO_MODULES:-} ${AMMONITE_SPLASH_SOUND_MODULES:-} \
             $AMMONITE_INITRAMFS_DRM_BASE ${AMMONITE_INITRAMFS_DRM_MODULES:-} ${AMMONITE_SPLASH_DRM_MODULES:-} \
             $AMMONITE_INITRAMFS_HID_BASE; do
        # Only modules that exist for this kernel; missing ones are skipped silently.
        [ -n "$(modinfo -k "$kernel" -F filename "$m" 2>/dev/null)" ] || continue
        hostonly='' instmods "$m"
    done
    return 0
}

install() {
    inst_multiple modprobe tr
    inst_script /usr/lib/ammonite-initramfs/ammonite-initramfs-preload /usr/lib/ammonite-initramfs/ammonite-initramfs-preload
    [ -r "${dracutsysrootdir-}/etc/default/ammonite-initramfs" ] && inst_simple /etc/default/ammonite-initramfs
    [ -r "${dracutsysrootdir-}/etc/default/ammonite-splash" ] && inst_simple /etc/default/ammonite-splash
    inst_simple /usr/lib/ammonite-initramfs/ammonite-initramfs-preload.service "$systemdsystemunitdir/ammonite-initramfs-preload.service"
    # systemd-udevd.service wants it and it is ordered Before=systemd-udevd.service, so it runs
    # before udevd starts coldplug, hence before systemd-udev-trigger and ammonite-splash.service.
    mkdir -p "$initdir$systemdsystemunitdir/systemd-udevd.service.wants"
    ln -sf ../ammonite-initramfs-preload.service \
        "$initdir$systemdsystemunitdir/systemd-udevd.service.wants/ammonite-initramfs-preload.service"
    return 0
}
