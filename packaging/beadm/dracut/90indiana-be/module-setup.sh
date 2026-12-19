#!/bin/bash
# dracut module 90indiana-be (IndianaDell scripts/system/setup-boot-environments.sh):
# canmount switcher for ZFS boot environments (pre-pivot hook). Only included when asked for in dracut.conf.d.
# shellcheck disable=SC2154
check() { require_binaries zfs zpool || return 1; return 255; }
depends() { echo zfs; return 0; }
install() {
	inst_hook pre-pivot 60 "$moddir/indiana-be-pivot.sh"
	[ -f /etc/default/indiana-be ] && inst_simple /etc/default/indiana-be
	inst_multiple sed wc mkdir mount
}
