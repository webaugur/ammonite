#!/bin/bash
# Ammonite Phase 2 spatial smoke test. Run as:
#   dbus-run-session -- xvfb-run -a -s "-screen 0 1600x1000x24" bash NOTES/phase2-smoke.sh
[ -n "$REAL_HOME" ] || REAL_HOME=/home/user
AMM=$REAL_HOME/.local/opt/ammonite/bin/ammonite
[ -n "$SHOT" ] || SHOT=$REAL_HOME/Documents/Grok_Automation/Ammonite/NOTES/screenshots/phase2-spatial-window.png
T=/tmp/ammonite-p2-smoke
rm -rf "$T"; mkdir -p "$T/home" "$T/A" "$T/B"
for i in $(seq 1 80); do touch "$T/A/file$i.txt"; done
export HOME=$T/home XDG_DATA_HOME=$T/home/.local/share GDK_BACKEND=x11 GSETTINGS_BACKEND=memory
LOG=$T/ammonite.log
closeall() { gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite --method org.gtk.Actions.Activate quit [] {} >/dev/null; }
running() { pgrep -fc "$AMM" ; }
count() { gdbus introspect --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite/window 2>/dev/null | grep -cE '^ +node [0-9]'; }
size() { xwininfo -root -tree | grep -E "\"$1\"" | grep -oE '[0-9]+x[0-9]+\+' | head -1 | tr -d '+'; }
meta() { gio info -a 'metadata::*' "$1" | grep ammonite-spatial | sed 's/^ */    /'; }

gio set "$T/B" metadata::ammonite-spatial-window-geometry 700x500
"$AMM" "$T/A" >>"$LOG" 2>&1 &
sleep 5
echo "1. open A           -> windows=$(count)  A size=$(size A)"
"$AMM" "$T/A" >>"$LOG" 2>&1; sleep 2
echo "2. open A again     -> windows=$(count)  (focus-if-open expects 1)"
"$AMM" "$T/B" >>"$LOG" 2>&1; sleep 3
echo "3. open B           -> windows=$(count)  B size=$(size B) (seeded 700x500)"
import -window root "$SHOT" 2>/dev/null && echo "   screenshot: $SHOT"
closeall; sleep 3   # File > Close All Windows (app.quit) closes each window normally
echo "4. after Close All  -> ammonite processes=$(running)"
echo "   A:"; meta "$T/A"
echo "   B:"; meta "$T/B"
gio set "$T/A" metadata::ammonite-spatial-window-geometry 820x560
"$AMM" "$T/A" >>"$LOG" 2>&1 &
sleep 5
echo "5. reopen A (meta 820x560) -> windows=$(count)  A size=$(size A)"
closeall; sleep 2
echo "   A after closing:"; meta "$T/A"
echo "criticals/warnings from ammonite:"
grep -E "CRITICAL|WARNING|Gtk-|GLib-|GLib-GIO" "$LOG" | grep -v prefer-dark | sort | uniq -c | head -20
echo "(end)"
