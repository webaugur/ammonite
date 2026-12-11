#!/bin/bash
# Ammonite pattern-pack smoke test. Run as:
#   dbus-run-session -- xvfb-run -a -s "-screen 0 1600x1000x24" bash NOTES/pattern-pack-smoke.sh
REAL_HOME=/home/user
AMM=$REAL_HOME/.local/opt/ammonite/bin/ammonite
SHOTDIR=$REAL_HOME/Documents/Grok_Automation/Ammonite/NOTES/screenshots
T=/tmp/ammonite-pattern-smoke
rm -rf "$T"; mkdir -p "$T/home" "$T/Test"
for i in $(seq 1 30); do touch "$T/Test/file$i.txt"; done
export HOME=$T/home XDG_DATA_HOME=$T/home/.local/share GDK_BACKEND=x11 GSETTINGS_BACKEND=memory
LOG=$T/ammonite.log

click() { python3 - "$1" "$2" <<'PY'
import ctypes, sys, time
x11 = ctypes.cdll.LoadLibrary("libX11.so.6"); xtst = ctypes.cdll.LoadLibrary("libXtst.so.6")
d = x11.XOpenDisplay(None)
xtst.XTestFakeMotionEvent(d, -1, int(sys.argv[1]), int(sys.argv[2]), 0); x11.XFlush(d); time.sleep(0.2)
xtst.XTestFakeButtonEvent(d, 1, 1, 0); x11.XFlush(d); time.sleep(0.1)
xtst.XTestFakeButtonEvent(d, 1, 0, 0); x11.XFlush(d)
PY
}
wins() { xwininfo -root -tree | grep -E '^\s+0x' | grep -v "has no name" ; }
meta() { gio info -a 'metadata::*' "$T/Test" | grep -E "ammonite-background" | sed 's/^ */    /'; echo "    (end metadata)"; }

gio set "$T/Test" metadata::ammonite-background-color "rgb(227,238,250)"
gio set "$T/Test" metadata::ammonite-spatial-window-geometry 1100x960
echo "0. seeded colour:"; meta
"$AMM" "$T/Test" >>"$LOG" 2>&1 &
sleep 6
echo "windows:"; wins
gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite/window/1 --method org.gtk.Actions.Activate "view.folder-background" "[]" "{}" 2>&1
sleep 3
echo "windows after dialog:"; wins
import -window root "$SHOTDIR/pattern-pack-dialog.png" && echo "screenshot: $SHOTDIR/pattern-pack-dialog.png"
echo "CLICK $CLICK_X $CLICK_Y"; cp "$SHOTDIR/pattern-pack-dialog.png" /home/user/.cache/ammonite-inspect/
if [ -n "$CLICK_X" ]; then
  click "$CLICK_X" "$CLICK_Y"; sleep 4
  echo "after click:"; meta
  import -window root "$SHOTDIR/pattern-pack-applied.png" && echo "screenshot: $SHOTDIR/pattern-pack-applied.png"
fi
gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite --method org.gtk.Actions.Activate quit [] {} >/dev/null; sleep 3
echo "criticals/warnings:"
grep -E "CRITICAL|WARNING" "$LOG" | sort | uniq -c | head -20
echo "(end)"
