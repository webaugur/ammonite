#!/bin/bash
# Spatial chrome v2 smoke test (sidebar + toolbar restored, status bar popup removed).
#   dbus-run-session -- xvfb-run -a -s "-screen 0 1600x1000x24" bash NOTES/spatial-chrome-v2-smoke.sh
AMM=/home/user/.local/opt/ammonite/bin/ammonite
SHOT=/home/user/Documents/Grok_Automation/Ammonite/NOTES/screenshots/phase2-spatial-chrome-v2.png
T=/tmp/ammonite-chrome-v2
rm -rf "$T"; mkdir -p "$T/home" "$T/SpatialChrome"
for i in $(seq 1 12); do mkdir -p "$T/SpatialChrome/Folder$i"; done
export HOME=$T/home XDG_DATA_HOME=$T/home/.local/share GDK_BACKEND=x11 GSETTINGS_BACKEND=memory GTK_A11Y=none
LOG=$T/ammonite.log
"$AMM" "$T/SpatialChrome" >>"$LOG" 2>&1 &
sleep 15
import -window root "$SHOT" && echo "screenshot: $SHOT"
echo "windows: $(xwininfo -root -tree | grep -E '"SpatialChrome"' | head -3)"
gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite --method org.gtk.Actions.Activate quit [] {} >/dev/null
sleep 3
echo "criticals/warnings from ammonite:"
grep -E "CRITICAL|WARNING" "$LOG" | grep -v prefer-dark | sort | uniq -c | head -20
echo "(end)"
