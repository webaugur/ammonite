#!/bin/sh
# pre-udev hook (priority 35, after 70dmsquash-live dmsquash-live-genrules.sh at 30).
# Redirects the 70dmsquash-live udev rule to /sbin/ammonite-verity-live-root when
# dm-verity verification is active for a live:* root.

command -v getarg > /dev/null || . /lib/dracut-lib.sh

case "${root-}" in
    live:*) ;;
    *) return 0 ;;
esac

_av_en=0
if [ -e /run/initramfs/ammonite-verity.active ]     || [ -n "$(getarg ammonite.verity_roothash= || getarg rd.ammonite.verity_roothash= || true)" ]     || getargbool 0 ammonite.verity     || getargbool 0 rd.ammonite.verity     || [ -s /conf/ammonite-verity.roothash ]     || [ -s /etc/ammonite-verity.roothash ]; then
    _av_en=1
fi

[ "$_av_en" = 1 ] || return 0

if [ -f /etc/udev/rules.d/99-live-squash.rules ]; then
    sed -i 's|/sbin/dmsquash-live-root|/sbin/ammonite-verity-live-root|g'         /etc/udev/rules.d/99-live-squash.rules
    info "ammonite-verity: routed 99-live-squash.rules through /sbin/ammonite-verity-live-root"
fi

return 0
