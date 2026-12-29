#!/bin/sh
# /sbin/ammonite-persist HANDLER LIVEDEV (webaugur/ammonite#77)
# Prepares the persistent overlay on the boot disk, then always hands over to the
# original live root HANDLER. Any failure leaves /run/overlayfs unset, so dracut's
# prepare-overlayfs.sh sets up its usual temporary overlay.
#
# Safety: the only disk touched is the one that holds LIVEDEV, and the only
# partition is the single one on that disk with the Ammonite persistence GPT type
# and an ext4 filesystem labeled "persistence".

PATH=/usr/sbin:/usr/bin:/sbin:/bin
export PATH LC_ALL=C

handler="$1"
livedev="$2"
defs=/etc/ammonite-persist/repart.d
mnt=/run/initramfs/overlayfs
log=/run/ammonite-persist.log
min_sectors=2097152   # 1 GiB; a smaller overlay would fill up during login

say() {
    echo "ammonite-persist: $*" >> "$log"
    echo "ammonite-persist: $*" >&2
}

fallback() {
    say "$*; using a temporary overlay"
    echo "mode=temporary" >> "$log"
}

rd() { read -r "$1" < "$2"; }

setup() {
    if [ -e /run/overlayfs ]; then
        [ -r /run/ammonite-persist.livedev ] && cat /run/ammonite-persist.livedev > /run/ammonite-persist.next
        return 0
    fi
    ptype=""
    while IFS='=' read -r k v; do
        [ "$k" = Type ] && ptype="$v"
    done < "$defs/10-persistence.conf"
    [ -n "$ptype" ] || { fallback "no partition type configured"; return; }

    dev=$(readlink -f "$livedev")
    sys=$(readlink -f "/sys/class/block/${dev##*/}")
    [ -n "$sys" ] && [ -d "$sys" ] || { fallback "cannot resolve $livedev"; return; }
    [ -e "$sys/partition" ] && sys="${sys%/*}"
    disk="/dev/${sys##*/}"
    case "${sys##*/}" in
        loop*|dm-*|md*|sr*|ram*|zram*|nbd*) fallback "$disk is not a physical disk"; return ;;
    esac
    [ -b "$disk" ] || { fallback "$disk is not a block device"; return; }
    rd ro "$sys/ro"
    [ "$ro" = 0 ] || { fallback "$disk is read-only"; return; }

    part=""; count=0; last=0
    for p in "$sys"/*; do
        [ -e "$p/partition" ] || continue
        rd start "$p/start"
        [ "$start" -gt "$last" ] && last=$start
        t=$(udevadm info -q property --property=ID_PART_ENTRY_TYPE --value "$p" 2>/dev/null)
        if [ "$t" = "$ptype" ]; then
            part="$p"; count=$((count + 1))
        fi
    done
    [ "$count" = 1 ] || { fallback "found $count persistence partitions on $disk"; return; }
    pdev="/dev/${part##*/}"
    [ "$(blkid -p -s TYPE -o value "$pdev" 2>/dev/null)" = ext4 ] || { fallback "$pdev is not ext4"; return; }
    [ "$(blkid -p -s LABEL -o value "$pdev" 2>/dev/null)" = persistence ] || { fallback "$pdev is not labeled persistence"; return; }
    grep -q "^$pdev " /proc/mounts && { fallback "$pdev is already mounted"; return; }

    # The kernel refuses to mount a whole disk while one of its partitions is
    # mounted, so the live filesystem must be mounted from its own partition.
    media=""
    if [ "$dev" != "$disk" ]; then
        media=$dev
    else
        label=$(blkid -p -s LABEL -o value "$disk" 2>/dev/null)
        for p in "$sys"/*; do
            [ -e "$p/partition" ] && [ "$p" != "$part" ] || continue
            c="/dev/${p##*/}"
            if [ -n "$label" ] && [ "$(blkid -p -s TYPE -o value "$c" 2>/dev/null)" = iso9660 ] \
                    && [ "$(blkid -p -s LABEL -o value "$c" 2>/dev/null)" = "$label" ]; then
                media=$c; break
            fi
        done
    fi
    [ -n "$media" ] || { fallback "the live filesystem on $disk has no mountable partition"; return; }

    rd start "$part/start"
    rd before "$part/size"
    if [ "$start" = "$last" ]; then
        systemd-repart --dry-run=no --empty=refuse --factory-reset=no --discard=no \
            --definitions="$defs" "$disk" >> "$log" 2>&1 < /dev/null
        rc=$?
        [ "$rc" = 0 ] || say "systemd-repart failed on $disk (status $rc)"
        udevadm settle --timeout=30 > /dev/null 2>&1
        rd num "$part/partition"
        partx -u --nr "$num" "$disk" >> "$log" 2>&1
        udevadm settle --timeout=30 > /dev/null 2>&1
    else
        say "$pdev is not the last partition on $disk; not growing it"
    fi
    rd after "$part/size"
    [ "$after" = "$before" ] || say "grew $pdev from $((before / 2048)) MiB to $((after / 2048)) MiB"
    [ "$after" -ge "$min_sectors" ] || { fallback "$pdev is only $((after / 2048)) MiB"; return; }

    e2fsck -p "$pdev" >> "$log" 2>&1 < /dev/null
    rc=$?
    [ "$rc" -le 1 ] || { fallback "e2fsck on $pdev failed (status $rc)"; return; }

    blocks=""; bsize=""
    while read -r k1 k2 k3; do
        case "$k1 $k2" in
            "Block count:") blocks=$k3 ;;
            "Block size:") bsize=$k3 ;;
        esac
    done <<EOF
$(dumpe2fs -h "$pdev" 2>/dev/null)
EOF
    [ -n "$blocks" ] && [ -n "$bsize" ] || { fallback "cannot read the $pdev superblock"; return; }
    want=$((after * 512 / bsize))
    if [ "$want" -gt "$blocks" ]; then
        e2fsck -f -p "$pdev" >> "$log" 2>&1 < /dev/null
        rc=$?
        [ "$rc" -le 1 ] || { fallback "e2fsck on $pdev failed (status $rc)"; return; }
        if resize2fs "$pdev" >> "$log" 2>&1 < /dev/null; then
            say "resized the filesystem on $pdev to $((after / 2048)) MiB"
        else
            fallback "resize2fs on $pdev failed"; return
        fi
    fi

    modprobe -q ext4 2>/dev/null
    modprobe -q overlay 2>/dev/null
    mkdir -p "$mnt"
    mount -n -t ext4 -o rw,noatime "$pdev" "$mnt" >> "$log" 2>&1 || { fallback "cannot mount $pdev"; return; }
    if ! grep -q "^[^ ]* $mnt ext4 rw" /proc/mounts \
            || ! mkdir -p "$mnt/overlayfs" "$mnt/ovlwork" 2>> "$log" \
            || ! chmod 755 "$mnt/overlayfs" "$mnt/ovlwork" 2>> "$log"; then
        umount "$mnt" 2>> "$log"
        fallback "$pdev is not writable"; return
    fi
    ln -sfn "$mnt/overlayfs" /run/overlayfs
    ln -sfn "$mnt/ovlwork" /run/ovlwork
    echo "$media" > /run/ammonite-persist.livedev
    echo "$media" > /run/ammonite-persist.next
    say "persistent overlay on $pdev, live filesystem from $media"
    echo "mode=persistent device=$pdev" >> "$log"
}

rm -f /run/ammonite-persist.next
( setup ) || true
[ -s /run/ammonite-persist.next ] && read -r livedev < /run/ammonite-persist.next
exec "$handler" "$livedev"
