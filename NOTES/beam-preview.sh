#!/bin/bash
# Live preview of the desktop transporter beam-in (with sound) from the
# _build tree, WITHOUT touching the running desktop, dconf or extensions.
# Opens a normal window showing your ~/Desktop icons (symlinked into
# /tmp/pictor-beam/preview, same positions) in a private D-Bus session with
# isolated HOME/XDG dirs; GSettings are in memory only.
#   bash ~/Documents/Grok_Automation/Ammonite/NOTES/beam-preview.sh
# Then: Enter = replay the beam (SIGUSR1), q + Enter = quit.
# (Test mode: --auto SECONDS replays once and quits; for Xvfb smoke runs.)
REPO=/home/user/Documents/Grok_Automation/Ammonite
BIN=$REPO/_build/src/ammonite-shell
T=/tmp/pictor-beam/preview
if [ -z "$INNER" ]; then
  [ -x "$BIN" ] || { echo "build first: nice -n19 ionice -c3 ninja -C $REPO/_build -j8"; exit 1; }
  rm -rf "$T"; mkdir -p "$T/home/Desktop" "$T/config" "$T/cache" "$T/data"
  # Mirror ~/Desktop as symlinks and record icon positions from the real metadata.
  : > "$T/positions"
  for f in "$HOME"/Desktop/* "$HOME"/Desktop/.[!.]*; do
    [ -e "$f" ] || continue
    n=$(basename "$f")
    ln -s "$f" "$T/home/Desktop/$n"
    p=$(gio info -a metadata::ammonite-icon-position "$f" 2>/dev/null | sed -n 's/.*ammonite-icon-position: //p')
    [ -n "$p" ] && printf '%s\t%s\n' "$n" "$p" >> "$T/positions"
  done
  [ -n "$(ls -A "$T/home/Desktop")" ] || for n in Notes.txt Projects Music; do mkdir -p "$T/home/Desktop/$n"; done
  export HOME=$T/home XDG_DATA_HOME=$T/data XDG_CONFIG_HOME=$T/config XDG_CACHE_HOME=$T/cache
  export GSETTINGS_BACKEND=memory GSETTINGS_SCHEMA_DIR=$REPO/_build/data GTK_A11Y=none
  export AMMONITE_BEAM_PREVIEW=1
  [ -n "$AMMONITE_BEAM_SOUND" ] || export AMMONITE_BEAM_SOUND=$REPO/data/sounds/ammonite-transporter-beam.oga
  INNER=1 exec dbus-run-session -- "$0" "$@"
fi
case "$HOME" in /tmp/pictor-beam/preview/*) ;; *) echo UNSAFE; exit 1;; esac
D=$HOME/Desktop
gio set -t string "$D" metadata::ammonite-icon-view-auto-layout false
while IFS=$'\t' read -r n p; do gio set -t string "$D/$n" metadata::ammonite-icon-position "$p"; done < "$T/positions"
"$BIN" "$D" > "$T/preview.log" 2>&1 &
sleep 1.5
PID=$(pgrep -n -f "^$BIN")
[ -n "$PID" ] || { echo "ammonite-shell did not start; see $T/preview.log"; exit 1; }
echo "Beam-in preview running (pid $PID)."
if [ "$1" = --auto ]; then
  sleep "$2"; kill -USR1 "$PID"; sleep 3
else
  while true; do
    read -r -p "Enter = beam again, q = quit: " a || break
    [ "$a" = q ] && break
    kill -USR1 "$PID" 2>/dev/null || break
  done
fi
"$BIN" --quit >/dev/null 2>&1; sleep 1; kill "$PID" 2>/dev/null
grep -E "CRITICAL|WARNING" "$T/preview.log" | grep -v prefer-dark | sort | uniq -c | head
echo "(preview closed)"
