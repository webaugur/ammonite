#!/bin/bash
# dbus-run-session -- xvfb-run -a -s "-screen 0 1600x1000x24" bash /tmp/ammonite-emblems/smoke.sh
AMM=${AMM_OVERRIDE:-/home/user/.local/opt/ammonite/bin/ammonite}
SHOTDIR=/home/user/Documents/Grok_Automation/Ammonite/NOTES/screenshots
T=/home/user/.cache/ammonite-inspect/emblems-smoke
rm -rf "$T"; mkdir -p "$T/Seeded"
mkdir -p "$T/cfg/gtk-4.0"
printf "[Settings]\ngtk-icon-theme-name=Yaru-blue-dark\n" > "$T/cfg/gtk-4.0/settings.ini"
export GDK_BACKEND=x11 XDG_CONFIG_HOME="$T/cfg"
LOG=$T/ammonite.log
python3 -c "import gi; from gi.repository import Gio; f=Gio.File.new_for_path('$T/Seeded'); info=Gio.FileInfo(); info.set_attribute_stringv('metadata::emblems', ['emblem-harddisk','emblem-library']); f.set_attributes_from_info(info, Gio.FileQueryInfoFlags.NONE, None)" 
gio info -a metadata::emblems "$T/Seeded" | tail -1
gio set "$T/Seeded" metadata::ammonite-spatial-window-geometry 900x700
"$AMM" "$T/Seeded" >>"$LOG" 2>&1 &
sleep 6
gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite/window/1 --method org.gtk.Actions.Activate "view.properties" "[]" "{}"; sleep 3
import -window root $T/props.png
python3 - "$EMB_X" "$EMB_Y" <<'PY'
import ctypes, sys, time
x11 = ctypes.cdll.LoadLibrary("libX11.so.6"); xtst = ctypes.cdll.LoadLibrary("libXtst.so.6")
d = x11.XOpenDisplay(None)
xtst.XTestFakeMotionEvent(d, -1, int(sys.argv[1]), int(sys.argv[2]), 0); x11.XFlush(d); time.sleep(0.2)
xtst.XTestFakeButtonEvent(d, 1, 1, 0); x11.XFlush(d); time.sleep(0.1)
xtst.XTestFakeButtonEvent(d, 1, 0, 0); x11.XFlush(d)
PY
sleep 3
import -window root $T/emblems.png
# scroll down inside emblems list
python3 - <<'PY'
import ctypes, time
x11 = ctypes.cdll.LoadLibrary("libX11.so.6"); xtst = ctypes.cdll.LoadLibrary("libXtst.so.6")
d = x11.XOpenDisplay(None)
xtst.XTestFakeMotionEvent(d, -1, 450, 500, 0); x11.XFlush(d)
for i in range(6):
    xtst.XTestFakeButtonEvent(d, 5, 1, 0); xtst.XTestFakeButtonEvent(d, 5, 0, 0); x11.XFlush(d); time.sleep(0.1)
PY
sleep 1
import -window root $T/emblems-scrolled.png
xwininfo -root -tree | grep -E '^\s+0x' | grep -v 'has no name'
gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite --method org.gtk.Actions.Activate quit [] {} >/dev/null; sleep 3
echo "criticals/warnings:"; grep -E "CRITICAL|WARNING" "$LOG" | sort | uniq -c | head -20; echo "(end)"
