#!/bin/sh
# Ammonite #41: make the ZFS kernel module available on live boots; never import pools here.
. /lib/ammonite-live-zfs-lib.sh
if _ammonite_live_boot; then
    modprobe -q zfs >/dev/null 2>&1 || true
fi
return 0 2>/dev/null || exit 0
