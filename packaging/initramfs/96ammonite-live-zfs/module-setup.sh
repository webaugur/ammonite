#!/bin/bash
# Ammonite #41: keep zfs and indiana-be in one unified initrd, but leave live roots to dmsquash-live.
# Numbered after 90zfs and 90indiana-be so it edits the copies those modules put into the initrd.
check() { return 0; }
depends() { return 0; }

_ammonite_replace() { # destination, temporary replacement (never edit a possibly hard-linked file in place)
    chmod --reference="$1" "$2" && mv -f "$2" "$1"
}

install() {
    local lib="" f t
    if [ -f "$initdir/usr/lib/dracut-zfs-lib.sh" ]; then lib="$initdir/usr/lib/dracut-zfs-lib.sh"
    elif [ -f "$initdir/lib/dracut-zfs-lib.sh" ]; then lib="$initdir/lib/dracut-zfs-lib.sh"
    fi
    [ -n "$lib" ] || return 0

    if ! grep -q '^decode_root_args() {' "$lib"; then
        dfatal "ammonite-live-zfs: decode_root_args() not found in $lib; cannot guard live roots"
        return 1
    fi
    inst_simple "$moddir/ammonite-live-zfs-lib.sh" /lib/ammonite-live-zfs-lib.sh
    t="$lib.ammonite"
    sed 's/^decode_root_args() {/_ammonite_zfs_decode_root_args() {/' "$lib" > "$t"
    cat >> "$t" <<'GUARD'

# Ammonite #41: live media keep their dmsquash-live root.
. /lib/ammonite-live-zfs-lib.sh
decode_root_args() {
    if _ammonite_live_boot; then return 1; fi
    _ammonite_zfs_decode_root_args "$@"
}
GUARD
    _ammonite_replace "$lib" "$t" || return 1

    for f in "$initdir"/var/lib/dracut/hooks/cmdline/*-parse-zfs.sh \
             "$initdir"/var/lib/dracut/hooks/pre-pivot/*-indiana-be-pivot.sh; do
        [ -f "$f" ] || continue
        t="$f.ammonite"
        {
            echo '# Ammonite #41: skip ZFS root selection and boot-environment changes on live boots.'
            echo '. /lib/ammonite-live-zfs-lib.sh'
            echo 'if _ammonite_live_boot; then return 0; fi'
            sed '1{/^#!/d;}' "$f"
        } > "$t"
        _ammonite_replace "$f" "$t" || return 1
    done

    inst_multiple cat mkdir true
    inst_script "$moddir/ammonite-live-zfs-generator" "$systemdutildir/system-generators/ammonite-live-zfs-generator"
    inst_hook pre-mount 05 "$moddir/ammonite-live-zfs-load.sh"
    return 0
}
