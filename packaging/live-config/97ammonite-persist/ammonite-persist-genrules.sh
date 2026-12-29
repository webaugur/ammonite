#!/bin/sh
# pre-udev hook (priority 40, after dmsquash-live at 30 and ammonite-verity at 35).
# Runs /sbin/ammonite-persist before the live root handler, while nothing on the
# boot disk is mounted yet.

command -v getarg > /dev/null || . /lib/dracut-lib.sh

case "${root-}" in
    live:/dev/*) ;;
    *) return 0 ;;
esac
getargbool 0 ammonite.persist || return 0
# Recovery always boots clean.
getargbool 0 ammonite.recovery && return 0

if [ -f /etc/udev/rules.d/99-live-squash.rules ]; then
    sed -i 's| /sbin/\([a-z-]*live-root\) | /sbin/ammonite-persist /sbin/\1 |' /etc/udev/rules.d/99-live-squash.rules
fi
return 0
