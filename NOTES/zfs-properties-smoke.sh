#!/bin/bash
# usage: dbus-run-session -- xvfb-run -a -s "-screen 0 1600x1000x24" bash /tmp/ammonite-zfs/smoke.sh TARGET TAG
AMM=/home/user/.local/opt/ammonite/bin/ammonite
T=/tmp/ammonite-zfs/$2
rm -rf "$T"; mkdir -p "$T/cfg/gtk-4.0"
printf "[Settings]\ngtk-icon-theme-name=Yaru-blue-dark\n" > "$T/cfg/gtk-4.0/settings.ini"
export GDK_BACKEND=x11 XDG_CONFIG_HOME="$T/cfg"
LOG=$T/ammonite.log
"$AMM" "$1" >>"$LOG" 2>&1 &
sleep 6
gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite/window/1 --method org.gtk.Actions.Activate "view.properties" "[]" "{}"; sleep 3
python3 - <<'PY2'
import ctypes, time
x11 = ctypes.cdll.LoadLibrary("libX11.so.6"); xtst = ctypes.cdll.LoadLibrary("libXtst.so.6")
d = x11.XOpenDisplay(None)
xtst.XTestFakeMotionEvent(d, -1, 450, 400, 0); x11.XFlush(d)
for i in range(15):
    xtst.XTestFakeButtonEvent(d, 5, 1, 0); xtst.XTestFakeButtonEvent(d, 5, 0, 0); x11.XFlush(d); time.sleep(0.08)
PY2
sleep 1
import -window root $T/props.png
if [ -n "$CLICK_X" ]; then
python3 - "$CLICK_X" "$CLICK_Y" <<'PY'
import ctypes, sys, time
x11 = ctypes.cdll.LoadLibrary("libX11.so.6"); xtst = ctypes.cdll.LoadLibrary("libXtst.so.6")
d = x11.XOpenDisplay(None)
xtst.XTestFakeMotionEvent(d, -1, int(sys.argv[1]), int(sys.argv[2]), 0); x11.XFlush(d); time.sleep(0.2)
xtst.XTestFakeButtonEvent(d, 1, 1, 0); x11.XFlush(d); time.sleep(0.1)
xtst.XTestFakeButtonEvent(d, 1, 0, 0); x11.XFlush(d)
PY
sleep 2
import -window root $T/zfs.png
python3 - <<'PY2'
import ctypes, time
x11 = ctypes.cdll.LoadLibrary("libX11.so.6"); xtst = ctypes.cdll.LoadLibrary("libXtst.so.6")
d = x11.XOpenDisplay(None)
xtst.XTestFakeMotionEvent(d, -1, 450, 400, 0); x11.XFlush(d)
for i in range(15):
    xtst.XTestFakeButtonEvent(d, 5, 1, 0); xtst.XTestFakeButtonEvent(d, 5, 0, 0); x11.XFlush(d); time.sleep(0.08)
PY2
sleep 1
import -window root $T/zfs-scrolled.png
fi
gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite --method org.gtk.Actions.Activate quit [] {} >/dev/null; sleep 2
echo "criticals/warnings ($2):"; grep -E "CRITICAL|WARNING" "$LOG" | sort | uniq -c | head -20; echo "(end)"
