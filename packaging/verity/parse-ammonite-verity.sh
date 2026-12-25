#!/bin/sh
# cmdline hook (priority 35, after 70dmsquash-live parse-dmsquash-live.sh at 30).
# Detects whether dm-verity verification should be enforced for this Live ISO boot.
# Safe no-op on non-live (ZFS/ext4/etc.) roots.

command -v getarg > /dev/null || . /lib/dracut-lib.sh

case "${root-}" in
    live:*) ;;
    *) return 0 ;;
esac

_av_rh_cmd="$(getarg ammonite.verity_roothash= || getarg rd.ammonite.verity_roothash= || true)"
_av_en=0
if [ -n "$_av_rh_cmd" ]     || getargbool 0 ammonite.verity     || getargbool 0 rd.ammonite.verity     || [ -s /conf/ammonite-verity.roothash ]     || [ -s /etc/ammonite-verity.roothash ]; then
    _av_en=1
fi

if [ "$_av_en" = 1 ]; then
    mkdir -p /run/initramfs
    : > /run/initramfs/ammonite-verity.active
    info "ammonite-verity: live dm-verity verification enabled"
fi

return 0
