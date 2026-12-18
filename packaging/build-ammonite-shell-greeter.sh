#!/usr/bin/env bash
# Build the ammonite-shell-greeter .deb (Architecture: all): replaces GDM as the
# login screen with greetd + tuigreet (dark theme), keeps boot auto-login,
# GNOME keyring PAM unlock and a cursor-free VT. GDM stays installed (gnome-shell
# Recommends it and ubuntu-desktop-minimal Depends on it) but is disabled.
#
# Everything the package does at install time lives in the helper
# /usr/sbin/ammonite-greeter-config (activate / deactivate / write / print /
# status); the maintainer scripts only call it. It never stops gdm or any
# running session: the switch takes effect at the next boot.
#
# Verified against the Ubuntu 26.04 (resolute) greetd 0.10.3-5 and tuigreet
# 0.9.1-6 packages: system user/group _greetd; unit greetd.service
# (Alias=display-manager.service, stock Conflicts=getty@tty7); stock
# /etc/pam.d/greetd already carries the (dash-prefixed) pam_gnome_keyring lines;
# tuigreet --theme components text/time/container/border/title/greet/prompt/
# input/action/button with ANSI names (black darkgray gray white cyan, light*),
# #rrggbb or 0-255.
#
# Usage: packaging/build-ammonite-shell-greeter.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-shell-greeter
UPSTREAM=0.1.0
DEBVER="${AMMONITE_DEBVER:-$UPSTREAM-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"
UNITDIR=/usr/lib/systemd/system

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/sbin" "$ROOT$UNITDIR/greetd.service.d" \
  "$ROOT/etc/default" "$ROOT/usr/share/doc/$PKG" "$ROOT/usr/share/man/man8"

# --- Helper: /usr/sbin/ammonite-greeter-config -------------------------------
cat > "$ROOT/usr/sbin/ammonite-greeter-config" <<'HELPER_EOF'
#!/bin/bash
# ammonite-greeter-config - generate and wire up the Ammonite greetd + tuigreet
# login screen. See ammonite-greeter-config(8).
#
# Test hook: AMMONITE_GREETER_ROOT=/some/dir (default: $DPKG_ROOT) runs against
# a sandbox tree; systemctl then gets --root=, and grub/tmpfiles steps are skipped.
set -u

PKGNAME=ammonite-shell-greeter
ROOT="${AMMONITE_GREETER_ROOT:-${DPKG_ROOT:-}}"
ROOT="${ROOT%/}"
DEFAULTS="${AMMONITE_GREETER_DEFAULTS:-$ROOT/etc/default/ammonite-shell-greeter}"
CONF="$ROOT/etc/greetd/config.toml"
PAMF="$ROOT/etc/pam.d/greetd"
GRUBD="$ROOT/etc/default/grub.d/60-ammonite-no-vt-cursor.cfg"
DMLINK="$ROOT/etc/systemd/system/display-manager.service"
DEFDM="$ROOT/etc/X11/default-display-manager"
STATE="$ROOT/var/lib/ammonite-shell-greeter"
STATEF="$STATE/state"
MARK="# ammonite-shell-greeter: managed"
PAM_BEGIN="# BEGIN ammonite-shell-greeter"
PAM_END="# END ammonite-shell-greeter"
DEFAULT_THEME="text=white;time=darkgray;container=black;border=darkgray;title=cyan;greet=white;prompt=cyan;input=white;action=darkgray;button=cyan"

log()  { printf '%s: %s\n' "$PKGNAME" "$*"; }
warn() { printf '%s: WARNING: %s\n' "$PKGNAME" "$*" >&2; }
die()  { printf '%s: ERROR: %s\n' "$PKGNAME" "$*" >&2; exit 1; }

load_defaults() {
  AUTOLOGIN=auto
  VT=1
  SESSION=ubuntu
  GREETER_USER=_greetd
  TUIGREET_OPTS="--time --remember --remember-user-session --asterisks"
  TUIGREET_THEME="$DEFAULT_THEME"
  HIDE_VT_CURSOR=yes
  if [ -r "$DEFAULTS" ]; then
    # shellcheck disable=SC1090
    . "$DEFAULTS"
  fi
  case "$VT" in
    ''|*[!0-9]*) case "$VT" in next|current) ;; *) warn "bad VT '$VT', using 1"; VT=1 ;; esac ;;
  esac
  case "$GREETER_USER" in
    ''|*[!a-z0-9_-]*) warn "bad GREETER_USER '$GREETER_USER', using _greetd"; GREETER_USER=_greetd ;;
  esac
  if [ -n "$(printf '%s' "$TUIGREET_THEME" | tr -d 'A-Za-z0-9;=#_ -')" ]; then
    warn "TUIGREET_THEME has unsupported characters; using the built-in dark theme"
    TUIGREET_THEME="$DEFAULT_THEME"
  fi
  if [ -n "$(printf '%s' "$TUIGREET_OPTS" | tr -d 'A-Za-z0-9 =:/._,-')" ]; then
    warn "TUIGREET_OPTS has unsupported characters; using the defaults"
    TUIGREET_OPTS="--time --remember --remember-user-session --asterisks"
  fi
}

state_get() { [ -r "$STATEF" ] && sed -n "s/^$1=//p" "$STATEF" | tail -n1; return 0; }
state_set() {
  mkdir -p "$STATE"
  { [ -r "$STATEF" ] && grep -v "^$1=" "$STATEF"; printf '%s=%s\n' "$1" "$2"; } > "$STATEF.new" || true
  mv -f "$STATEF.new" "$STATEF"
}

sysctl_() {
  [ -n "${AMMONITE_GREETER_NO_SYSTEMCTL:-}" ] && return 0
  command -v systemctl >/dev/null 2>&1 || return 0
  systemctl ${ROOT:+--root="$ROOT"} "$@"
}

unit_exists() {
  local d
  for d in usr/lib/systemd/system lib/systemd/system etc/systemd/system; do
    [ -e "$ROOT/$d/$1" ] && return 0
  done
  return 1
}

# Prints the GDM auto-login user (AutomaticLoginEnable=true + AutomaticLogin=), or nothing.
detect_gdm_autologin() {
  local f
  for f in "$ROOT/etc/gdm3/custom.conf" "$ROOT/etc/gdm/custom.conf" "$ROOT/etc/gdm3/daemon.conf"; do
    [ -r "$f" ] || continue
    awk '
      /^[[:space:]]*\[/ { sec = tolower($0); gsub(/[[:space:]]/, "", sec); next }
      sec == "[daemon]" && /^[[:space:]]*[A-Za-z]+[[:space:]]*=/ {
        line = $0; sub(/^[[:space:]]*/, "", line)
        i = index(line, "="); k = substr(line, 1, i - 1); v = substr(line, i + 1)
        gsub(/[[:space:]]/, "", k); gsub(/^[[:space:]]+|[[:space:]]+$/, "", v)
        k = tolower(k)
        if (k == "automaticloginenable") en = tolower(v)
        else if (k == "automaticlogin") user = v
      }
      END { if ((en == "true" || en == "1" || en == "yes" || en == "on") && user != "") print user }
    ' "$f"
    return 0
  done
  return 0
}

toml_str() { printf '%s' "$1" | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g'; }

gen_config() {
  local login="" df exec_line="" names="" cmd theme vtval
  case "$AUTOLOGIN" in
    auto) login="$(detect_gdm_autologin)" ;;
    off|no|none|false|"") login="" ;;
    *) login="$AUTOLOGIN" ;;
  esac
  if [ -n "$login" ] && ! getent passwd "$login" >/dev/null 2>&1; then
    warn "auto-login user '$login' does not exist; leaving out [initial_session]"
    login=""
  fi
  if [ -n "$login" ]; then
    df="$ROOT/usr/share/wayland-sessions/$SESSION.desktop"
    if [ -r "$df" ]; then
      exec_line="$(sed -n 's/^Exec=//p' "$df" | head -n1 | sed 's/ *%[A-Za-z]//g')"
      names="$(sed -n 's/^DesktopNames=//p' "$df" | head -n1)"
      names="${names%;}"
      names="${names//;/:}"
      [ -n "$names" ] || names="$SESSION"
    fi
    if [ -z "$exec_line" ]; then
      warn "no Exec= in $df; leaving out [initial_session]"
      login=""
    fi
  fi
  case "$VT" in next|current) vtval="\"$VT\"" ;; *) vtval="$VT" ;; esac

  printf '%s\n' "$MARK"
  printf '%s\n' "# Generated by ammonite-greeter-config from /etc/default/ammonite-shell-greeter."
  printf '%s\n' "# Edit that file and run: sudo ammonite-greeter-config write"
  printf '%s\n' "# To maintain this file by hand, delete the first line (the package then leaves it alone)."
  printf '\n[terminal]\nvt = %s\n' "$vtval"
  if [ -n "$login" ]; then
    # Same session environment tuigreet sets for the chosen wayland session.
    cmd="env XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=$names XDG_SESSION_DESKTOP=$SESSION $exec_line"
    printf '\n# Boot auto-login (from GDM AutomaticLogin). Runs once per boot; logging out shows the greeter.\n'
    printf '[initial_session]\ncommand = "%s"\nuser = "%s"\n' "$(toml_str "$cmd")" "$(toml_str "$login")"
  fi
  theme=""
  [ -n "$TUIGREET_THEME" ] && theme=" --theme '$TUIGREET_THEME'"
  cmd="/usr/bin/tuigreet $TUIGREET_OPTS --sessions /usr/share/wayland-sessions$theme"
  printf '\n[default_session]\ncommand = "%s"\nuser = "%s"\n' "$(toml_str "$cmd")" "$(toml_str "$GREETER_USER")"
}

cmd_write() {
  local force="${1:-}" tmp
  mkdir -p "$(dirname "$CONF")" "$STATE"
  tmp="$(mktemp "$CONF.XXXXXX")" || die "cannot create a temporary file next to $CONF"
  if ! gen_config > "$tmp"; then rm -f "$tmp"; die "could not generate the greetd configuration"; fi
  if [ -e "$CONF" ]; then
    if grep -qxF "$MARK" "$CONF"; then
      :
    elif [ -e "$STATE/managed" ] && [ "$force" != "--force" ]; then
      rm -f "$tmp"
      log "$CONF was taken over by hand (marker line removed); leaving it alone (write --force overwrites)."
      return 0
    elif [ ! -e "$STATE/config.toml.orig" ]; then
      cp -p "$CONF" "$STATE/config.toml.orig"
      log "backed up the existing $CONF to $STATE/config.toml.orig"
    else
      cp -p "$CONF" "$STATE/config.toml.$(date +%Y%m%d%H%M%S).bak"
      log "backed up the existing $CONF to $STATE/"
    fi
  fi
  if [ -e "$CONF" ] && cmp -s "$tmp" "$CONF"; then
    rm -f "$tmp"
    log "$CONF already up to date"
  else
    chmod 644 "$tmp"
    mv -f "$tmp" "$CONF"
    log "wrote $CONF"
  fi
  : > "$STATE/managed"
}

ensure_pam() {
  local need_auth=1 need_session=1
  if [ ! -f "$PAMF" ]; then warn "$PAMF missing; skipping the keyring PAM lines"; return 0; fi
  grep -Eq '^[[:space:]]*-?auth[[:space:]]+[^#]*pam_gnome_keyring\.so' "$PAMF" && need_auth=0
  grep -Eq '^[[:space:]]*-?session[[:space:]]+[^#]*pam_gnome_keyring\.so' "$PAMF" && need_session=0
  if [ "$need_auth" = 0 ] && [ "$need_session" = 0 ]; then
    log "$PAMF already unlocks the GNOME keyring (pam_gnome_keyring.so present)"
    return 0
  fi
  grep -qxF "$PAM_BEGIN" "$PAMF" && return 0
  [ -n "$(tail -c1 "$PAMF")" ] && printf '\n' >> "$PAMF"
  {
    printf '%s\n' "$PAM_BEGIN"
    [ "$need_auth" = 1 ] && printf '%s\n' "-auth        optional        pam_gnome_keyring.so"
    [ "$need_session" = 1 ] && printf '%s\n' "-session     optional        pam_gnome_keyring.so auto_start"
    printf '%s\n' "$PAM_END"
  } >> "$PAMF"
  log "added pam_gnome_keyring.so lines to $PAMF"
}

remove_pam() {
  [ -f "$PAMF" ] || return 0
  if grep -qxF "$PAM_BEGIN" "$PAMF"; then
    sed -i "/^$PAM_BEGIN\$/,/^$PAM_END\$/d" "$PAMF"
    log "removed the pam_gnome_keyring.so block from $PAMF"
  fi
}

run_update_grub() {
  [ -z "$ROOT" ] || return 0
  if command -v update-grub >/dev/null 2>&1 && [ -d /boot/grub ]; then
    log "running update-grub"
    update-grub >/dev/null 2>&1 || warn "update-grub failed; run it by hand"
  fi
}

ensure_grub() {
  case "$HIDE_VT_CURSOR" in yes|true|1|on) ;; *) return 0 ;; esac
  mkdir -p "$(dirname "$GRUBD")"
  cat > "$GRUBD.new" <<'GRUB_EOF'
# ammonite-shell-greeter: hide the blinking cursor on blank virtual consoles.
case " $GRUB_CMDLINE_LINUX_DEFAULT " in
  *" vt.global_cursor_default="*) ;;
  *) GRUB_CMDLINE_LINUX_DEFAULT="$GRUB_CMDLINE_LINUX_DEFAULT vt.global_cursor_default=0" ;;
esac
GRUB_EOF
  if [ -e "$GRUBD" ] && cmp -s "$GRUBD.new" "$GRUBD"; then
    rm -f "$GRUBD.new"
  else
    mv -f "$GRUBD.new" "$GRUBD"
    log "wrote $GRUBD"
    run_update_grub
  fi
}

remove_grub() {
  if [ -e "$GRUBD" ]; then
    rm -f "$GRUBD"
    log "removed $GRUBD"
    run_update_grub
  fi
}

link_is() { [ -L "$DMLINK" ] && [ "$(basename "$(readlink "$DMLINK")")" = "$1" ]; }

# Make display-manager.service point at unit $1 (Debian's deb-systemd-helper first,
# then systemctl --force, then the symlink the unit's Alias= would create).
enable_dm() {
  local unit="$1" d target=""
  if [ -z "$ROOT" ] && command -v deb-systemd-helper >/dev/null 2>&1; then
    deb-systemd-helper unmask "$unit" >/dev/null 2>&1 || true
    deb-systemd-helper enable "$unit" >/dev/null 2>&1 || true
  fi
  link_is "$unit" && return 0
  sysctl_ enable --force "$unit" >/dev/null 2>&1 || true
  link_is "$unit" && return 0
  for d in usr/lib/systemd/system lib/systemd/system; do
    [ -e "$ROOT/$d/$unit" ] && { target="/$d/$unit"; break; }
  done
  [ -n "$target" ] || return 1
  mkdir -p "$(dirname "$DMLINK")"
  ln -sf "$target" "$DMLINK"
}

switch_to_greetd() {
  local cur="" u
  if [ -L "$DMLINK" ]; then cur="$(basename "$(readlink "$DMLINK")")"; fi
  if [ -n "$cur" ] && [ "$cur" != greetd.service ]; then state_set prev_dm "$cur"; fi
  if [ -f "$DEFDM" ] && [ -z "$(state_get prev_default_dm)" ] && [ "$(head -n1 "$DEFDM")" != /usr/sbin/greetd ]; then
    state_set prev_default_dm "$(head -n1 "$DEFDM")"
  fi
  # Disable (never stop) the display manager that is currently enabled, plus gdm.
  for u in $cur gdm3.service gdm.service; do
    [ "$u" = greetd.service ] && continue
    unit_exists "$u" || continue
    if [ -z "$ROOT" ] && command -v deb-systemd-helper >/dev/null 2>&1; then
      deb-systemd-helper disable "$u" >/dev/null 2>&1 || true
    fi
    sysctl_ disable "$u" >/dev/null 2>&1 || true
  done
  enable_dm greetd.service
  if link_is greetd.service; then
    log "display-manager.service now points at greetd.service (gdm disabled, not stopped)"
  else
    warn "display-manager.service does not point at greetd.service yet; run: sudo systemctl enable --force greetd.service"
  fi
  if [ -f "$DEFDM" ]; then
    printf '%s\n' /usr/sbin/greetd > "$DEFDM"
    log "set $DEFDM to /usr/sbin/greetd"
  fi
  if [ -z "$ROOT" ] && command -v systemd-tmpfiles >/dev/null 2>&1; then
    systemd-tmpfiles --create tuigreet.conf >/dev/null 2>&1 || true
  fi
  if [ -z "$ROOT" ] && ! getent passwd "$GREETER_USER" >/dev/null 2>&1; then
    warn "greeter user '$GREETER_USER' does not exist (greetd creates _greetd when it is configured)"
  fi
}

switch_back() {
  local prev
  sysctl_ disable greetd.service >/dev/null 2>&1 || true
  prev="$(state_get prev_dm)"
  if [ -z "$prev" ] && unit_exists gdm3.service; then prev=gdm3.service; fi
  if [ -n "$prev" ] && unit_exists "$prev"; then
    enable_dm "$prev"
    if link_is "$prev"; then
      log "re-enabled $prev (greetd disabled, not stopped)"
    else
      warn "could not re-enable $prev; run: sudo systemctl enable --force $prev"
    fi
  fi
  if [ -f "$DEFDM" ] && [ "$(head -n1 "$DEFDM")" = /usr/sbin/greetd ]; then
    prev="$(state_get prev_default_dm)"
    if [ -z "$prev" ] && [ -x "$ROOT/usr/sbin/gdm3" ]; then prev=/usr/sbin/gdm3; fi
    if [ -n "$prev" ]; then printf '%s\n' "$prev" > "$DEFDM"; log "restored $DEFDM to $prev"; fi
  fi
}

restore_config() {
  if [ -e "$CONF" ] && grep -qxF "$MARK" "$CONF"; then
    if [ -e "$STATE/config.toml.orig" ]; then
      cp -p "$STATE/config.toml.orig" "$CONF"
      log "restored the original $CONF"
    else
      warn "no backup of the original $CONF; leaving the generated file (greetd is disabled anyway)"
    fi
  fi
  rm -f "$STATE/managed"
}

need_root() {
  [ -n "$ROOT" ] || [ "$(id -u)" = 0 ] || die "must be run as root (sudo ammonite-greeter-config $1)"
}

cmd_activate() {
  [ -x "$ROOT/usr/sbin/greetd" ] || die "greetd is not installed"
  [ -x "$ROOT/usr/bin/tuigreet" ] || die "tuigreet is not installed"
  cmd_write
  ensure_pam
  ensure_grub
  switch_to_greetd
  log "done. Nothing was stopped: the current gdm session keeps running."
  log "The greetd/tuigreet login screen takes effect at the next reboot."
}

cmd_deactivate() {
  switch_back
  restore_config
  remove_pam
  remove_grub
  log "greetd disabled and gdm restored. Nothing was stopped; takes effect at the next reboot."
}

cmd_status() {
  local cur="(none)"
  [ -L "$DMLINK" ] && cur="$(readlink "$DMLINK")"
  printf 'display-manager.service -> %s\n' "$cur"
  printf 'default-display-manager: %s\n' "$( [ -f "$DEFDM" ] && head -n1 "$DEFDM" || echo '(none)')"
  if [ -e "$CONF" ] && grep -qxF "$MARK" "$CONF"; then echo "$CONF: managed by $PKGNAME"; else echo "$CONF: not managed by $PKGNAME"; fi
  printf 'GDM auto-login user detected: %s\n' "$(detect_gdm_autologin | sed 's/^$/(none)/')"
  [ -e "$GRUBD" ] && echo "VT cursor: hidden via $GRUBD" || echo "VT cursor: not configured"
  grep -q 'pam_gnome_keyring\.so' "$PAMF" 2>/dev/null && echo "PAM: pam_gnome_keyring.so present in $PAMF" || echo "PAM: no pam_gnome_keyring.so in $PAMF"
}

usage() {
  cat <<USAGE
Usage: ammonite-greeter-config COMMAND
  print            print the generated /etc/greetd/config.toml
  write [--force]  (re)write /etc/greetd/config.toml from /etc/default/ammonite-shell-greeter
  activate         write + keyring PAM + VT cursor + switch gdm -> greetd (never stops anything)
  deactivate       undo activate (restores gdm and the original config.toml)
  status           show what is wired up
USAGE
}

load_defaults
case "${1:-}" in
  print)      gen_config ;;
  write)      need_root write; cmd_write "${2:-}" ;;
  activate)   need_root activate; cmd_activate ;;
  deactivate) need_root deactivate; cmd_deactivate ;;
  status)     cmd_status ;;
  -h|--help|help) usage ;;
  *)          usage >&2; exit 2 ;;
esac
HELPER_EOF
bash -n "$ROOT/usr/sbin/ammonite-greeter-config"

# --- Default settings (a conffile) -------------------------------------------
cat > "$ROOT/etc/default/ammonite-shell-greeter" <<'DEFAULTS_EOF'
# /etc/default/ammonite-shell-greeter - settings for ammonite-greeter-config.
# After editing, apply with: sudo ammonite-greeter-config write
# (reboot to see it; a running session is never touched).

# Boot auto-login: "auto" copies AutomaticLoginEnable=true / AutomaticLogin=USER
# from /etc/gdm3/custom.conf, "off" disables it, or give a user name.
AUTOLOGIN="auto"

# Virtual terminal for the greeter (a number, "next" or "current"). GDM used tty1.
VT="1"

# Wayland session started by the auto-login: /usr/share/wayland-sessions/SESSION.desktop
SESSION="ubuntu"

# User the greeter runs as (created by the greetd package).
GREETER_USER="_greetd"

# tuigreet options (see tuigreet(1)); --sessions and --theme are added automatically.
TUIGREET_OPTS="--time --remember --remember-user-session --asterisks"

# tuigreet --theme: component=color;... Components: text time container border
# title greet prompt input action button. Colors: black red green yellow blue
# magenta cyan gray darkgray lightred lightgreen lightyellow lightblue
# lightmagenta lightcyan white, #rrggbb, or 0-255. Dark theme: black box, gray
# frame, cyan title/prompt/keys, white text.
TUIGREET_THEME="text=white;time=darkgray;container=black;border=darkgray;title=cyan;greet=white;prompt=cyan;input=white;action=darkgray;button=cyan"

# Hide the blinking cursor on blank virtual consoles (vt.global_cursor_default=0
# through /etc/default/grub.d). "no" to leave the kernel command line alone.
HIDE_VT_CURSOR="yes"
DEFAULTS_EOF
echo /etc/default/ammonite-shell-greeter > "$ROOT/DEBIAN/conffiles"

# --- systemd drop-in: greetd on tty1 like GDM (stock unit only displaces tty7) -
cat > "$ROOT$UNITDIR/greetd.service.d/10-ammonite-tty1.conf" <<'UNIT_EOF'
# ammonite-shell-greeter: greetd's stock unit only displaces getty@tty7; the
# Ammonite config puts the greeter on tty1 (where GDM ran).
[Unit]
After=getty@tty1.service
Conflicts=getty@tty1.service
UNIT_EOF

# --- Maintainer scripts --------------------------------------------------------
cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
  H="${DPKG_ROOT:-}/usr/sbin/ammonite-greeter-config"
  if [ -x "$H" ]; then
    "$H" activate || echo "ammonite-shell-greeter: WARNING: activation reported problems; see: ammonite-greeter-config status" >&2
  fi
fi
exit 0
EOF
cat > "$ROOT/DEBIAN/prerm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = remove ]; then
  H="${DPKG_ROOT:-}/usr/sbin/ammonite-greeter-config"
  if [ -x "$H" ]; then
    "$H" deactivate || echo "ammonite-shell-greeter: WARNING: could not fully restore gdm; see: ammonite-greeter-config status" >&2
  fi
fi
exit 0
EOF
cat > "$ROOT/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = purge ]; then
  rm -rf "${DPKG_ROOT:-}/var/lib/ammonite-shell-greeter"
fi
exit 0
EOF
chmod 755 "$ROOT" "$ROOT/DEBIAN" "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/prerm" "$ROOT/DEBIAN/postrm"
for s in postinst prerm postrm; do sh -n "$ROOT/DEBIAN/$s"; done

# --- Docs ------------------------------------------------------------------------
cat > "$ROOT/usr/share/man/man8/ammonite-greeter-config.8" <<'MAN_EOF'
.TH AMMONITE-GREETER-CONFIG 8 "" "ammonite-shell-greeter" "System Administration"
.SH NAME
ammonite-greeter-config \- wire up the greetd + tuigreet login screen in place of GDM
.SH SYNOPSIS
.B ammonite-greeter-config
.RI { print | write | activate | deactivate | status }
.SH DESCRIPTION
Generates /etc/greetd/config.toml from /etc/default/ammonite-shell-greeter: VT 1, an
[initial_session] copied from GDM's AutomaticLogin settings in /etc/gdm3/custom.conf (so
boot auto-login keeps working), and a [default_session] that runs tuigreet with a dark theme.
.PP
.B activate
(run by the package's postinst) also makes sure /etc/pam.d/greetd unlocks the GNOME keyring,
installs /etc/default/grub.d/60-ammonite-no-vt-cursor.cfg (vt.global_cursor_default=0, then
update-grub), disables gdm3.service and enables greetd.service. It never stops gdm or a running
session; the switch happens at the next boot.
.B deactivate
(run by prerm on removal) undoes all of it and restores the original config.toml.
.PP
If the first line of /etc/greetd/config.toml is removed the file is treated as hand-maintained
and is not rewritten (use "write --force" to take it back).
.SH FILES
/etc/default/ammonite-shell-greeter, /etc/greetd/config.toml, /var/lib/ammonite-shell-greeter/
.SH SEE ALSO
greetd(1), greetd(5), tuigreet(1)
MAN_EOF
gzip -9n -f "$ROOT/usr/share/man/man8/ammonite-greeter-config.8"

cat > "$ROOT/usr/share/doc/$PKG/README.Debian" <<'EOF'
ammonite-shell-greeter
======================

Replaces GDM's login screen with greetd + tuigreet (dark theme). gdm3 stays
installed (ubuntu-desktop-minimal depends on it) but is disabled.

Takes effect at the next reboot. Installing or removing never stops gdm or an
open session.

Settings: /etc/default/ammonite-shell-greeter, then: sudo ammonite-greeter-config write
Status:   ammonite-greeter-config status
Undo:     sudo apt remove ammonite-shell-greeter   (re-enables gdm, restores config.toml)
Emergency (from a text console): systemctl enable --force gdm3.service; reboot

Caveats
 * GNOME Shell's Super+L lock screen authenticates through GDM; with GDM
   disabled, locking the screen may not be able to unlock again. Log out instead.
 * Auto-login does not unlock the GNOME keyring (same as GDM auto-login); logging
   in with the password at the greeter does, via pam_gnome_keyring.so.
 * Not masking user-session-migration.service: it was only a GDM-greeter cost and
   still migrates settings in your own session.
 * A gdm3 upgrade may re-enable gdm3.service; re-run: sudo ammonite-greeter-config activate
EOF
cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOF
$PKG ($DEBVER) stable; urgency=medium

  * Initial release: greetd + tuigreet (dark theme) in place of GDM, boot
    auto-login carried over from /etc/gdm3/custom.conf, GNOME keyring PAM
    unlock, no blinking cursor on blank VTs, greeter on tty1. gdm3 is disabled,
    never stopped or removed; removing the package restores it.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOF
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

find "$ROOT/usr" "$ROOT/etc" -type d -exec chmod 755 {} +
find "$ROOT/usr" "$ROOT/etc" -type f -exec chmod 644 {} +
chmod 755 "$ROOT/usr/sbin/ammonite-greeter-config"
( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

# --- Overlap check against the other Ammonite packages ---
( cd "$ROOT" && find usr etc \( -type f -o -type l \) -printf '/%p\n' ) | LC_ALL=C sort > "$ROOT.paths"
for other in "$REPO"/packaging/out/ammonite-*_*.deb; do
  [ -f "$other" ] || continue
  [ "$(dpkg-deb -f "$other" Package)" = "$PKG" ] && continue
  OP="$(dpkg-deb -c "$other" | awk '$1 !~ /^d/ {print $6}' | sed 's#^\./#/#' | LC_ALL=C sort -u)"
  CLASH="$(LC_ALL=C comm -12 <(printf '%s\n' "$OP") "$ROOT.paths" | grep -v '^/usr/share/doc/' || true)"
  [ -z "$CLASH" ] || { echo "ERROR: overlap with $(basename "$other"):" >&2; echo "$CLASH" >&2; exit 1; }
done
echo "Overlap check OK: no files shared with the other Ammonite packages"
rm -f "$ROOT.paths"

SIZE="$(du -ks "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END {print s}')"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: greetd (>= 0.10.3), tuigreet (>= 0.9.1)
Recommends: gnome-keyring, libpam-gnome-keyring
Section: admin
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: greetd + tuigreet dark login screen in place of GDM (Ammonite)
 Replaces the GDM login screen with greetd and the tuigreet text greeter in a
 dark theme (black box, gray frame, cyan title and prompt, white text). Boot
 auto-login is carried over from GDM's AutomaticLogin setting in
 /etc/gdm3/custom.conf, the GNOME keyring is unlocked on password login, the
 greeter runs on tty1 and blank virtual consoles lose their blinking cursor
 (vt.global_cursor_default=0).
 .
 gdm3 stays installed (ubuntu-desktop-minimal depends on it) but is disabled;
 removing this package re-enables it and restores /etc/greetd/config.toml.
 Installing or removing never stops gdm or an open session: the change takes
 effect at the next reboot. Configure with /etc/default/ammonite-shell-greeter
 and ammonite-greeter-config(8).
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
