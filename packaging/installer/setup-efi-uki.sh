#!/bin/bash
# setup-efi-uki.sh — boot Linux straight from UEFI (no GRUB) with a Unified Kernel Image (UKI).
#
# What it does (Tower5810, Ubuntu 26.04, ZFS root, dracut initramfs, Secure Boot off):
#   * builds /boot/efi/EFI/Linux/ammonite-current.efi  (newest kernel + its initrd + your cmdline, via ukify)
#     and keeps the one before it as ammonite-previous.efi (rollback)
#   * keeps your kernel arguments in ONE editable file: /etc/kernel/cmdline
#     (first run: copied from /proc/cmdline minus BOOT_IMAGE= and initrd=)
#   * installs /usr/local/sbin/ammonite-uki (a copy of this script) and two hooks that rebuild the UKI on every
#     kernel or initramfs update:  /etc/kernel/postinst.d/zz-ammonite-uki  and  /etc/initramfs/post-update.d/zz-ammonite-uki
#   * adds UEFI boot entries "Ammonite Direct EFI" and "Ammonite Direct EFI (Previous)" at the FRONT of BootOrder.
#     The existing Ubuntu/GRUB, Windows, Ventoy and USB entries stay behind them (F12 menu fallback).
# It never touches /boot/grub, never runs grub-install/update-grub, never writes the MBR or the BIOS boot area,
# so legacy BIOS boot (GRUB) is left exactly as it is.
#
# Run (first time and to refresh):  sudo bash ~/Documents/IndianaDell/scripts/system/setup-efi-uki.sh
# Needs:  sudo apt install systemd-ukify systemd-boot-efi   (efibootmgr is already installed)
#
# Options:
#   --dry-run       print every action; change nothing (no root needed)
#   --build-only    only rebuild the UKI files (what the hooks call); no hooks, no NVRAM
#   --no-nvram      do everything except the efibootmgr entries / BootOrder
#   --uninstall     remove hooks, UEFI entries and the UKI files (/etc/kernel/cmdline and GRUB are left alone)
#   --kversion V    build for kernel V instead of the newest one in /boot
#   --force         continue even if Secure Boot is on and the UKI is unsigned
#   --quiet         only warnings and errors (used by the hooks)
#   -h, --help
# Secure Boot: an unsigned UKI is rejected when Secure Boot is on. Turn it off in firmware, or sign the UKI:
#   sudo UKI_SB_KEY=/path/db.key UKI_SB_CERT=/path/db.crt bash setup-efi-uki.sh   (the db key must be enrolled)
# Test hooks (no root): UKI_ROOT=/tmp/fake builds under /tmp/fake/{boot,boot/efi,etc} and skips NVRAM.
set -euo pipefail

ROOT=${UKI_ROOT:-}
ESP=$ROOT/boot/efi
BOOT=$ROOT/boot
ETCK=$ROOT/etc/kernel
ETCI=$ROOT/etc/initramfs/post-update.d
SBIN=$ROOT/usr/local/sbin
CMDLINE_FILE=$ETCK/cmdline
UKI_DIR=$ESP/EFI/Linux
CUR=$UKI_DIR/ammonite-current.efi
PREV=$UKI_DIR/ammonite-previous.efi
LABEL_CUR="Ammonite Direct EFI"
LABEL_PREV="Ammonite Direct EFI (Previous)"
LOADER_CUR='\EFI\Linux\ammonite-current.efi'
LOADER_PREV='\EFI\Linux\ammonite-previous.efi'
HELPER=$SBIN/ammonite-uki
HOOK_KERNEL=$ETCK/postinst.d/zz-ammonite-uki
HOOK_INITRAMFS=$ETCI/zz-ammonite-uki
UKIFY=${UKIFY:-ukify}
STUB=${UKI_STUB:-/usr/lib/systemd/boot/efi/linuxx64.efi.stub}
LOCK=${UKI_LOCK:-/run/lock/ammonite-uki.lock}
PROC_CMDLINE=${UKI_PROC_CMDLINE:-/proc/cmdline}

DRY=0; BUILD_ONLY=0; NO_NVRAM=0; UNINSTALL=0; FORCE=0; QUIET=0; KVER=""
log()  { [ "$QUIET" -eq 1 ] || echo "$*"; }
warn() { echo "WARN: $*" >&2; }
die()  { echo "ERROR: $*" >&2; exit 1; }
act()  { if [ "$DRY" -eq 1 ]; then echo "  [dry-run] $*"; else "$@"; fi; }
usage() { sed -n '2,/^set -euo/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'; }

while [ $# -gt 0 ]; do
  case $1 in
    --dry-run) DRY=1 ;;
    --build-only) BUILD_ONLY=1 ;;
    --no-nvram) NO_NVRAM=1 ;;
    --uninstall) UNINSTALL=1 ;;
    --kversion) shift; [ $# -gt 0 ] || die "--kversion needs a value"; KVER=$1 ;;
    --force) FORCE=1 ;;
    --quiet) QUIET=1 ;;
    -h|--help) usage; exit 0 ;;
    *) die "unknown option: $1 (try --help)" ;;
  esac
  shift
done
[ "$DRY" -eq 1 ] && QUIET=0
[ -n "$ROOT" ] && NO_NVRAM=1   # test tree: never touch NVRAM

if [ "$DRY" -eq 0 ] && [ -z "$ROOT" ] && [ "$(id -u)" -ne 0 ]; then
  die "Run with sudo (or add --dry-run to just see what would happen)."
fi

# ---------- environment checks ----------
if [ -z "$ROOT" ] && [ ! -d /sys/firmware/efi ]; then
  if [ "$BUILD_ONLY" -eq 1 ]; then warn "not booted via UEFI; UKI files are still rebuilt"; NO_NVRAM=1
  else die "This boot is legacy BIOS, not UEFI: /sys/firmware/efi is missing. Reboot into UEFI first (GRUB BIOS boot is untouched)."; fi
fi

secure_boot_on() {
  local v
  [ -z "$ROOT" ] || return 1
  if command -v mokutil >/dev/null 2>&1 && v=$(mokutil --sb-state 2>/dev/null); then
    case $v in *"SecureBoot enabled"*) return 0 ;; *) return 1 ;; esac
  fi
  for v in /sys/firmware/efi/efivars/SecureBoot-*; do
    [ -r "$v" ] || continue
    [ "$(od -An -t u1 -j4 -N1 "$v" | tr -d ' ')" = 1 ] && return 0
  done
  return 1
}

SIGN_ARGS=()
if [ -n "${UKI_SB_KEY:-}" ] && [ -n "${UKI_SB_CERT:-}" ]; then
  SIGN_ARGS=(--signtool sbsign --secureboot-private-key "$UKI_SB_KEY" --secureboot-certificate "$UKI_SB_CERT")
fi
if secure_boot_on; then
  if [ ${#SIGN_ARGS[@]} -eq 0 ]; then
    msg="Secure Boot is ON and the UKI would be unsigned: firmware will REJECT it. Turn Secure Boot off in firmware setup, or sign it (UKI_SB_KEY=... UKI_SB_CERT=... with a key enrolled in db)."
    if [ "$FORCE" -eq 1 ] || [ "$UNINSTALL" -eq 1 ]; then warn "$msg"
    elif [ "$DRY" -eq 1 ]; then warn "$msg (a real run stops here unless --force)"
    else die "$msg  (--force to continue anyway)"; fi
  else
    log "Secure Boot is ON; UKI will be signed with $UKI_SB_CERT"
  fi
else
  log "Secure Boot: off (an unsigned UKI boots fine)"
fi

# ---------- NVRAM helpers ----------
bootnum_for() { # label -> hex bootnum (exact label match; the path after the tab is ignored)
  efibootmgr 2>/dev/null | awk -F'\t' -v want="$1" '
    match($1, /^Boot[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][* ] /) { n=substr($1,5,4); l=substr($1,RLENGTH+1); if (l==want) { print n; exit } }'
}

# ---------- uninstall ----------
if [ "$UNINSTALL" -eq 1 ]; then
  log "Uninstalling Ammonite direct-EFI boot (GRUB, BIOS boot and /etc/kernel/cmdline are not touched)"
  if [ "$NO_NVRAM" -eq 0 ] && command -v efibootmgr >/dev/null 2>&1; then
    for l in "$LABEL_CUR" "$LABEL_PREV"; do
      n=$(bootnum_for "$l" || true)
      if [ -n "$n" ]; then act efibootmgr -B -b "$n" >/dev/null; log "  removed UEFI entry Boot$n ($l)"; fi
    done
  fi
  for f in "$HOOK_KERNEL" "$HOOK_INITRAMFS" "$HELPER" "$CUR" "$PREV"; do
    if [ -e "$f" ]; then act rm -f "$f"; log "  removed $f"; fi
  done
  log "Done."; exit 0
fi

# ---------- prerequisites ----------
missing=()
command -v "$UKIFY" >/dev/null 2>&1 || missing+=("systemd-ukify (ukify)")
[ -f "$STUB" ] || missing+=("systemd-boot-efi ($STUB)")
if [ "$NO_NVRAM" -eq 0 ] && [ "$BUILD_ONLY" -eq 0 ]; then
  command -v efibootmgr >/dev/null 2>&1 || missing+=("efibootmgr")
fi
if [ ${#missing[@]} -gt 0 ]; then
  msg="missing: ${missing[*]}. Install with:  sudo apt install systemd-ukify systemd-boot-efi efibootmgr"
  if [ "$DRY" -eq 1 ]; then warn "$msg (a real run stops here)"; else die "$msg"; fi
fi

if [ -z "$ROOT" ] && ! mountpoint -q "$ESP"; then
  if [ "$DRY" -eq 1 ]; then warn "$ESP is not mounted"; else die "$ESP is not mounted (the EFI System Partition must be mounted there)."; fi
fi
if [ "$DRY" -eq 0 ]; then
  mkdir -p "$(dirname "$LOCK")"
  exec 9>"$LOCK"
  flock -w 120 9 || die "another ammonite-uki run holds $LOCK"
fi

# ---------- pick kernel + initrd ----------
kernels=()
if [ -d "$BOOT" ]; then
  while IFS= read -r v; do
    if [ -e "$BOOT/vmlinuz-$v" ] && [ -e "$BOOT/initrd.img-$v" ]; then kernels+=("$v"); fi
  done < <(find "$BOOT" -maxdepth 1 -name 'vmlinuz-*' -printf '%f\n' 2>/dev/null | sed 's/^vmlinuz-//' | sort -V -r)
fi
[ ${#kernels[@]} -gt 0 ] || die "no /boot/vmlinuz-VERSION with a matching /boot/initrd.img-VERSION found"
if [ -n "$KVER" ]; then
  if [ ! -e "$BOOT/vmlinuz-$KVER" ] || [ ! -e "$BOOT/initrd.img-$KVER" ]; then die "kernel $KVER (vmlinuz + initrd.img) not found in $BOOT"; fi
else
  KVER=${kernels[0]}
fi
OLDER=""
for v in "${kernels[@]}"; do
  if [ "$v" != "$KVER" ]; then OLDER=$v; break; fi
done
log "Kernel for ammonite-current.efi: $KVER   (older kernel for rollback seed: ${OLDER:-none})"

# ---------- kernel command line (one clean editable file) ----------
make_cmdline() {
  local toks=() keep=() t
  read -r -a toks < "$PROC_CMDLINE" || true
  for t in "${toks[@]}"; do
    case $t in BOOT_IMAGE=*|initrd=*) ;; *) keep+=("$t") ;; esac
  done
  echo "${keep[*]}"
}
if [ ! -s "$CMDLINE_FILE" ]; then
  CMDLINE=$(make_cmdline)
  [ -n "$CMDLINE" ] || die "empty command line from $PROC_CMDLINE"
  log "Creating $CMDLINE_FILE from $PROC_CMDLINE (minus BOOT_IMAGE= and initrd=):"
  log "  $CMDLINE"
  if [ "$DRY" -eq 1 ]; then echo "  [dry-run] write $CMDLINE_FILE"; else
    mkdir -p "$ETCK"; printf '%s\n' "$CMDLINE" > "$CMDLINE_FILE.tmp"; chmod 0644 "$CMDLINE_FILE.tmp"; mv -f "$CMDLINE_FILE.tmp" "$CMDLINE_FILE"
  fi
else
  CMDLINE=$(tr '\n' ' ' < "$CMDLINE_FILE" | sed -E 's/^ +//; s/ +$//; s/ +/ /g')
  log "Using $CMDLINE_FILE:"
  log "  $CMDLINE"
fi
case " $CMDLINE " in *" root="*) ;; *) warn "kernel command line has no root= (the UKI will not find the root filesystem)" ;; esac

# ---------- build ----------
fsize() { stat -c %s "$1"; }
build_uki() { # build_uki VERSION OUTFILE
  local v=$1 target=$2 cf
  cf=$(mktemp "${TMPDIR:-/tmp}/ammonite-uki-cmdline.XXXXXX")
  printf '%s' "$CMDLINE" > "$cf"
  if ! "$UKIFY" build --linux "$BOOT/vmlinuz-$v" --initrd "$BOOT/initrd.img-$v" --cmdline "@$cf" \
        --uname "$v" --os-release "@$ROOT/usr/lib/os-release" --stub "$STUB" ${SIGN_ARGS[@]+"${SIGN_ARGS[@]}"} --output "$target" >/dev/null; then
    rm -f "$cf" "$target"; die "ukify failed for kernel $v"
  fi
  rm -f "$cf"
}
stub_size=400000
[ -f "$STUB" ] && stub_size=$(fsize "$STUB")
est=$(( $(fsize "$BOOT/vmlinuz-$KVER") + $(fsize "$BOOT/initrd.img-$KVER") + stub_size + 1048576 ))
free=$(df -Pk "$ESP" 2>/dev/null | awk 'NR==2{print $4*1024}')
free=${free:-0}
need=$(( est * 3 ))   # new .tmp + previous copy + one more UKI of headroom
log "EFI System Partition $ESP: free $((free/1048576)) MiB, UKI about $((est/1048576)) MiB, need $((need/1048576)) MiB"
DROPPED_PREV=0
if [ "$free" -lt "$need" ] && [ -f "$PREV" ]; then
  # A 1 GiB ESP (installer default before #110) cannot hold a new UKI next to current + previous.
  # The rollback copy is the one file we can give up: current stays bootable.
  warn "not enough free space on $ESP ($((free/1048576)) MiB free, $((need/1048576)) MiB needed); removing rollback $PREV to make room"
  if [ "$DRY" -eq 1 ]; then
    echo "  [dry-run] rm -f $PREV"
    free=$(( free + $(fsize "$PREV") ))
  else
    rm -f "$PREV"; sync
    free=$(df -Pk "$ESP" 2>/dev/null | awk 'NR==2{print $4*1024}'); free=${free:-0}
  fi
  DROPPED_PREV=1
  log "EFI System Partition $ESP: free $((free/1048576)) MiB after removing the rollback, need $((need/1048576)) MiB"
fi
if [ "$free" -lt "$need" ]; then
  if [ "$DRY" -eq 1 ]; then warn "not enough free space on $ESP"; else die "not enough free space on $ESP ($((free/1048576)) MiB free, $((need/1048576)) MiB needed)"; fi
fi

if [ "$DRY" -eq 1 ]; then
  echo "  [dry-run] mkdir -p $UKI_DIR; remove stale *.tmp"
  echo "  [dry-run] ukify build --linux $BOOT/vmlinuz-$KVER --initrd $BOOT/initrd.img-$KVER --cmdline @<tmpfile> --uname $KVER --os-release @$ROOT/usr/lib/os-release --stub $STUB --output $CUR.tmp"
  if [ -e "$CUR" ]; then echo "  [dry-run] if $CUR.tmp differs from $CUR: copy $CUR -> $PREV (via .tmp + mv), then mv $CUR.tmp $CUR; else discard the .tmp"
  else echo "  [dry-run] mv $CUR.tmp $CUR"; fi
  if [ ! -e "$PREV" ] && [ -n "$OLDER" ]; then echo "  [dry-run] no $PREV yet: build it from older kernel $OLDER"; fi
else
  mkdir -p "$UKI_DIR"
  rm -f "$CUR.tmp" "$PREV.tmp"
  build_uki "$KVER" "$CUR.tmp"
  if [ -e "$CUR" ] && cmp -s "$CUR" "$CUR.tmp"; then
    rm -f "$CUR.tmp"; log "ammonite-current.efi already up to date ($KVER)"
  else
    if [ -e "$CUR" ]; then
      cp "$CUR" "$PREV.tmp"; mv -f "$PREV.tmp" "$PREV"
      log "Rotated previous UKI -> $PREV"
    fi
    sync
    mv -f "$CUR.tmp" "$CUR"
    log "Built $CUR ($(( $(fsize "$CUR") / 1048576 )) MiB, kernel $KVER)"
  fi
  if [ ! -e "$PREV" ] && [ -n "$OLDER" ] && [ "$DROPPED_PREV" -eq 0 ]; then
    build_uki "$OLDER" "$PREV.tmp"; mv -f "$PREV.tmp" "$PREV"
    log "Seeded rollback $PREV from kernel $OLDER"
  fi
  sync
fi
if [ "$BUILD_ONLY" -eq 1 ]; then log "Build-only done."; exit 0; fi

# ---------- helper copy + hooks ----------
hook_body() { cat <<'HOOK'
#!/bin/sh
# Installed by IndianaDell scripts/system/setup-efi-uki.sh — rebuilds the direct-EFI UKI after kernel/initramfs updates.
# Never touches GRUB or the BIOS boot path. A failure here must not fail the kernel/initramfs update.
[ -x /usr/local/sbin/ammonite-uki ] || exit 0
/usr/local/sbin/ammonite-uki --build-only --quiet || echo "ammonite-uki: UKI rebuild failed (GRUB boot is unaffected); run: sudo /usr/local/sbin/ammonite-uki --build-only" >&2
exit 0
HOOK
}
if [ "$DRY" -eq 1 ]; then
  echo "  [dry-run] install -m 0755 $0 $HELPER"
  echo "  [dry-run] write $HOOK_KERNEL (0755)  -> calls $HELPER --build-only --quiet"
  echo "  [dry-run] write $HOOK_INITRAMFS (0755)  -> calls $HELPER --build-only --quiet"
else
  mkdir -p "$SBIN" "$ETCK/postinst.d" "$ETCI"
  install -m 0755 "$0" "$HELPER.tmp"; mv -f "$HELPER.tmp" "$HELPER"
  for h in "$HOOK_KERNEL" "$HOOK_INITRAMFS"; do
    hook_body > "$h.tmp"; chmod 0755 "$h.tmp"; mv -f "$h.tmp" "$h"
  done
  log "Installed $HELPER and hooks:"; log "  $HOOK_KERNEL"; log "  $HOOK_INITRAMFS"
fi

# ---------- UEFI NVRAM ----------
if [ "$NO_NVRAM" -eq 1 ]; then log "NVRAM left alone (--no-nvram / test tree)."; exit 0; fi

dev=$(findmnt -n -o SOURCE --target "$ESP") || die "cannot find the device behind $ESP"
disk="/dev/$(lsblk -ndo PKNAME "$dev" | head -n1)"
part=$(lsblk -ndo PARTN "$dev" | head -n1 | tr -d ' ')
if [ ! -b "$disk" ] || [ -z "$part" ]; then die "cannot work out disk/partition number for $dev (got disk='$disk' part='$part')"; fi
log "EFI System Partition: $dev = disk $disk partition $part"

ensure_entry() { # ensure_entry LABEL LOADER -> prints bootnum (log lines go to stderr)
  local label=$1 loader=$2 n line
  n=$(bootnum_for "$label" || true)
  if [ -n "$n" ]; then
    line=$(efibootmgr 2>/dev/null | grep -E "^Boot$n" | head -n1)
    if printf '%s' "$line" | grep -qiF -- "$loader"; then
      log "  UEFI entry Boot$n \"$label\" already present" >&2
      echo "$n"; return 0
    fi
    log "  UEFI entry Boot$n \"$label\" points elsewhere; recreating" >&2
    act efibootmgr -B -b "$n" >/dev/null
  fi
  if [ "$DRY" -eq 1 ]; then
    echo "  [dry-run] efibootmgr -c -d $disk -p $part -L \"$label\" -l '$loader'" >&2
    echo "NEW"; return 0
  fi
  efibootmgr -c -d "$disk" -p "$part" -L "$label" -l "$loader" >/dev/null
  n=$(bootnum_for "$label")
  [ -n "$n" ] || die "efibootmgr did not create \"$label\""
  log "  created UEFI entry Boot$n \"$label\"" >&2
  echo "$n"
}
n_cur=$(ensure_entry "$LABEL_CUR" "$LOADER_CUR")
if [ -e "$PREV" ] || [ "$DRY" -eq 1 ]; then n_prev=$(ensure_entry "$LABEL_PREV" "$LOADER_PREV"); else n_prev=""; log "  no $PREV yet; Previous entry skipped"; fi

old_order=$(efibootmgr 2>/dev/null | sed -n 's/^BootOrder: *//p')
new_order="$n_cur"
[ -z "$n_prev" ] || new_order="$new_order,$n_prev"
IFS=',' read -r -a oo <<< "$old_order"
for b in "${oo[@]}"; do
  [ -n "$b" ] || continue
  if [ "$b" != "$n_cur" ] && [ "$b" != "$n_prev" ]; then new_order="$new_order,$b"; fi
done
log "BootOrder: ${old_order:-<none>}  ->  $new_order"
if [ "$old_order" = "$new_order" ]; then log "BootOrder already correct"; else act efibootmgr -o "$new_order" >/dev/null; fi
log "Done. GRUB (UEFI entry and legacy BIOS) is untouched. Reboot to use the direct UEFI entry; F12 still offers Ubuntu/GRUB."
