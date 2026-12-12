#!/bin/bash
# Beam-in smoke test (Xvfb + private D-Bus, isolated HOME, silent: pw-play is
# replaced by a logger). Run as:
#   dbus-run-session -- xvfb-run -a -s "-screen 0 1280x800x24" bash NOTES/beam-in-smoke.sh
REPO=/home/user/Documents/Grok_Automation/Ammonite
BIN=$REPO/_build/src/ammonite-shell
NOTES=$REPO/NOTES
OUT=$NOTES/screenshots/beam-in-smoke
T=/tmp/pictor-beam/smoke
rm -rf "$T"; mkdir -p "$T/home/Desktop" "$T/bin" "$OUT"
case "$T" in /tmp/pictor-beam/*) ;; *) echo UNSAFE; exit 1;; esac
for f in Notes.txt Budget.ods Photo.png Readme.md; do echo "$f" > "$T/home/Desktop/$f"; done
mkdir -p "$T/home/Desktop/Projects" "$T/home/Desktop/Music"
printf '#!/bin/sh\necho "$(date +%%s.%%N) pw-play $*" >> %s/sound.log\n' "$T" > "$T/bin/pw-play"; chmod +x "$T/bin/pw-play"
export HOME=$T/home XDG_DATA_HOME=$T/home/.local/share XDG_CONFIG_HOME=$T/config XDG_CACHE_HOME=$T/cache
export GDK_BACKEND=x11 GSETTINGS_BACKEND=memory GTK_A11Y=none GSETTINGS_SCHEMA_DIR=$REPO/_build/data
export PATH=$T/bin:$PATH AMMONITE_BEAM_SOUND=$REPO/data/sounds/ammonite-transporter-beam.oga
export G_DEBUG=fatal-criticals
LOG=$T/desktop.log
"$BIN" --desktop >>"$LOG" 2>&1 &
DP=$!
# Frames during the first beam (window maps after the desktop loads).
for i in $(seq -w 1 24); do import -window root "$T/auto-$i.png" 2>/dev/null; sleep 0.12; done
sleep 4
import -window root "$OUT/after-beam.png"
echo "--- replay via ammonite-shell --replay-beam"
"$BIN" --replay-beam >>"$T/replay.log" 2>&1; echo "replay exit=$?"
sleep 0.55; import -window root "$OUT/replay-mid.png"
sleep 3
echo "--- replay via SIGUSR1"
kill -USR1 $DP; sleep 0.5; import -window root "$OUT/sigusr1-mid.png"; sleep 3
kill -0 $DP && echo "desktop still alive after SIGUSR1"
echo "--- sound log"; cat "$T/sound.log"
"$BIN" --close-desktop >>"$T/replay.log" 2>&1
sleep 2; kill -0 $DP 2>/dev/null && { echo "desktop did not exit"; kill $DP; } || { wait $DP; echo "desktop exit=$?"; }
# keep a few auto frames
ls "$T"/auto-*.png | wc -l
echo "--- criticals/warnings"
grep -E "CRITICAL|WARNING|Gtk-|GLib-|Adwaita-" "$LOG" "$T/replay.log" | grep -v prefer-dark | sort | uniq -c | head -20
echo "(end)"
