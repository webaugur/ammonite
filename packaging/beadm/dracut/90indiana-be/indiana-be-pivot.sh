#!/bin/sh
# indiana-be-pivot.sh — dracut pre-pivot hook from IndianaDell scripts/system/setup-boot-environments.sh.
# Makes canmount follow the boot environment (BE) being booted, so only its datasets auto-mount:
#   booted BE tree (root + children, and bpool/BOOT/<prefix><be>): canmount restored from org.webaugur.be:canmount
#   every other BE tree: canmount=on -> noauto (old value saved in org.webaugur.be:canmount)
# then writes a fresh zfs-list.cache to /run and binds it over /sysroot/etc/zfs/zfs-list.cache so
# zfs-mount-generator sees the right datasets. With a single BE it does nothing at all.
# Every failure is non-fatal: the boot goes on exactly as without this hook.
_ibe_props="name,mountpoint,canmount,atime,relatime,devices,exec,readonly,setuid,nbmand,encroot,keylocation,org.openzfs.systemd:requires,org.openzfs.systemd:requires-mounts-for,org.openzfs.systemd:before,org.openzfs.systemd:after,org.openzfs.systemd:wanted-by,org.openzfs.systemd:required-by,org.openzfs.systemd:nofail,org.openzfs.systemd:ignore"

_ibe_flip() { # CONTAINER BOOTED_DATASET
	zfs list -H -o name -r -t filesystem "$1" 2>/dev/null | sed 1d | while read -r _d; do
		_cur=$(zfs get -H -o value canmount "$_d")
		_sav=$(zfs get -H -o value org.webaugur.be:canmount "$_d")
		case "$_d/" in
		"$2"/*)
			case "$_sav" in on|off|noauto) [ "$_cur" = "$_sav" ] || zfs set canmount="$_sav" "$_d" ;; esac ;;
		*)
			if [ "$_cur" = on ]; then
				case "$_sav" in on|off|noauto) ;; *) zfs set org.webaugur.be:canmount=on "$_d" ;; esac
				zfs set canmount=noauto "$_d"
			fi ;;
		esac
	done
}

_ibe_main() {
	BOOT_CONTAINER=bpool/BOOT; DS_PREFIX=ubuntu_
	# shellcheck disable=SC1091
	[ -r /etc/default/indiana-be ] && . /etc/default/indiana-be
	_root=$(getarg root=)
	case "$_root" in ZFS=*) _ds=${_root#ZFS=} ;; zfs:*) _ds=${_root#zfs:} ;; *) return 0 ;; esac
	case "$_ds" in ""|AUTO) return 0 ;; esac
	_ct=${_ds%/*}
	[ "$(zfs list -H -o name -d 1 -t filesystem "$_ct" 2>/dev/null | sed 1d | wc -l)" -gt 1 ] || return 0
	_be=${_ds##*/}; _be=${_be#"$DS_PREFIX"}
	info "indiana-be: booting BE $_be ($_ds); setting canmount for all boot environments"
	_ibe_flip "$_ct" "$_ds"
	_bpool=${BOOT_CONTAINER%%/*}
	if ! zpool list -H -o name "$_bpool" >/dev/null 2>&1; then
		zpool import -N -d /dev/disk/by-id "$_bpool" >/dev/null 2>&1 || warn "indiana-be: could not import $_bpool; /boot may mount the wrong BE"
	fi
	if zpool list -H -o name "$_bpool" >/dev/null 2>&1; then _ibe_flip "$BOOT_CONTAINER" "$BOOT_CONTAINER/$DS_PREFIX$_be"; fi
	if [ -d /sysroot/etc/zfs/zfs-list.cache ]; then
		mkdir -p /run/indiana-be/zfs-list.cache
		for _p in $(zpool list -H -o name); do
			[ -e "/sysroot/etc/zfs/zfs-list.cache/$_p" ] || continue
			zfs list -H -t filesystem -o "$_ibe_props" -r "$_p" > "/run/indiana-be/zfs-list.cache/$_p" 2>/dev/null
		done
		mount --bind /run/indiana-be/zfs-list.cache /sysroot/etc/zfs/zfs-list.cache || warn "indiana-be: could not bind the fresh zfs-list.cache"
	fi
	return 0
}
_ibe_main || true
