#!/bin/sh
# /sbin/ammonite-verity-live-root - Fail-closed dm-verity (SHA-256) opener for
# Ammonite Live ISO squashfs, handing /dev/mapper/ammonite-rootfs to
# /sbin/dmsquash-live-root (70dmsquash-live).
#
# Root hash sources:
#   1. /conf/ammonite-verity.roothash (appended cpio in initrd) or /etc/ammonite-verity.roothash
#   2. ammonite.verity_roothash=<64hex> and/or rd.ammonite.verity_roothash=<64hex> on cmdline
# If multiple sources are present, they MUST match exactly.
# Fails closed: never falls back to an unverified squashfs.

command -v getarg > /dev/null || . /lib/dracut-lib.sh
command -v det_fs > /dev/null || . /lib/fs-lib.sh

PATH=/usr/sbin:/usr/bin:/sbin:/bin

ammonite_verity_fail() {
    echo "ammonite-verity: FATAL: $* - refusing to boot an unverified squashfs" > /dev/kmsg 2>/dev/null || true
    echo "ammonite-verity: FATAL: $*" >> /run/ammonite-verity.log 2>/dev/null || true
    echo "ammonite-verity: FATAL: $* - refusing to boot an unverified squashfs" > /dev/console 2>/dev/null || true
    die "ammonite-verity: $*"
    exit 1
}

[ -n "${1-}" ] || ammonite_verity_fail "no live media device passed"
livedev="$1"
av_name="ammonite-rootfs"

# If already opened (e.g. retried initqueue), hand straight to dmsquash-live-root.
if [ -b "/dev/mapper/$av_name" ]; then
    exec /sbin/dmsquash-live-root "/dev/mapper/$av_name"
fi

# Resolve and cross-check root hash (fail-closed).
av_cmd1="$(getarg ammonite.verity_roothash= || true)"
av_cmd2="$(getarg rd.ammonite.verity_roothash= || true)"
if [ -n "$av_cmd1" ] && [ -n "$av_cmd2" ] && [ "$av_cmd1" != "$av_cmd2" ]; then
    ammonite_verity_fail "cmdline root hash mismatch: ammonite.verity_roothash vs rd.ammonite.verity_roothash"
fi
av_cmd="${av_cmd1:-$av_cmd2}"

av_ird=""
if [ -r /conf/ammonite-verity.roothash ]; then
    read -r av_ird < /conf/ammonite-verity.roothash || true
elif [ -r /etc/ammonite-verity.roothash ]; then
    read -r av_ird < /etc/ammonite-verity.roothash || true
fi

if [ -n "$av_cmd" ] && [ -n "$av_ird" ] && [ "$av_cmd" != "$av_ird" ]; then
    ammonite_verity_fail "root hash mismatch: cmdline $av_cmd vs initrd $av_ird"
fi

av_rh="${av_ird:-$av_cmd}"
av_src="initrd"
[ -n "$av_ird" ] || av_src="cmdline"
[ -n "$av_cmd" ] && [ -n "$av_ird" ] && av_src="initrd+cmdline"

case "$av_rh" in
    ""|*[!0-9a-f]*) ammonite_verity_fail "no valid lowercase hex root hash (initrd or ammonite.verity_roothash=)" ;;
esac
[ "${#av_rh}" -eq 64 ] || ammonite_verity_fail "root hash length is ${#av_rh}, expected 64 hex chars"

# Mount live ISO media at a private mountpoint (NOT /run/initramfs/live, so
# dmsquash-live-root does not replace SQUASHED=/dev/mapper/ammonite-rootfs
# with the unverified squashfs file).
av_mnt="/run/initramfs/ammonite-verity-media"
mkdir -m 0755 -p "$av_mnt"
if ! ismounted "$av_mnt"; then
    livedev_fstype="$(det_fs "$livedev")"
    load_fstype "$livedev_fstype"
    mount -n -t "$livedev_fstype" -o ro "$livedev" "$av_mnt"         || ammonite_verity_fail "failed to mount live media $livedev ($livedev_fstype)"
fi

live_dir="$(getarg rd.live.dir= || true)"
[ -n "$live_dir" ] || live_dir="casper"
squash_image="$(getarg rd.live.squashimg= || true)"
[ -n "$squash_image" ] || squash_image="filesystem.squashfs"

av_img="$av_mnt/$live_dir/$squash_image"
if [ ! -e "$av_img" ] && [ -e "$av_mnt/LiveOS/squashfs.img" ]; then
    av_img="$av_mnt/LiveOS/squashfs.img"
fi
[ -e "$av_img" ] || ammonite_verity_fail "squashfs image not found at $av_img"

av_hash_arg="$(getarg rd.ammonite.verity_hash= || getarg ammonite.verity_hash= || true)"
if [ -n "$av_hash_arg" ]; then
    av_hash="$av_mnt/${av_hash_arg#/}"
else
    case "$av_img" in
        *.squashfs) av_hash="${av_img%.squashfs}.verity" ;;
        *)          av_hash="${av_img}.verity" ;;
    esac
fi
[ -e "$av_hash" ] || ammonite_verity_fail "hash tree $av_hash is missing"

modprobe -q dm-verity 2>/dev/null || true
modprobe -q loop 2>/dev/null || true
modprobe -q squashfs 2>/dev/null || true

av_dl="$(losetup -f --show -r "$av_img")" || ammonite_verity_fail "losetup $av_img failed"
av_hl="$(losetup -f --show -r "$av_hash")" || ammonite_verity_fail "losetup $av_hash failed"

veritysetup open "$av_dl" "$av_name" "$av_hl" "$av_rh" >&2     || ammonite_verity_fail "veritysetup open failed (bad root hash or corrupt hash tree)"

[ -b "/dev/mapper/$av_name" ] || dmsetup mknodes >&2 || true
[ -b "/dev/mapper/$av_name" ] || ammonite_verity_fail "/dev/mapper/$av_name did not appear"

av_st="$(dmsetup status "$av_name" 2>&1)"
case "$av_st" in
    *" verity V"*) ;;
    *) ammonite_verity_fail "dm-verity status not valid: $av_st" ;;
esac

echo "ammonite-verity: $av_img verified via $av_hash, root hash $av_rh ($av_src), $av_st" > /dev/kmsg 2>/dev/null || true
echo "data=$av_dl hash=$av_hl roothash=$av_rh source=$av_src status=$av_st" >> /run/ammonite-verity.log 2>/dev/null || true

exec /sbin/dmsquash-live-root "/dev/mapper/$av_name"
