#!/bin/bash
# Clean Up commands smoke test (manual icon layout). Run as:
#   dbus-run-session -- xvfb-run -a -s "-screen 0 1600x1000x24" bash NOTES/cleanup-smoke.sh
AMM=/home/user/.local/opt/ammonite/bin/ammonite-shell
NOTES=/home/user/Documents/Grok_Automation/Ammonite/NOTES
S=$NOTES/screenshots/cleanup-smoke; mkdir -p "$S"
T=/tmp/ammonite-cleanup; D=$T/Canvas
rm -rf "$T"; mkdir -p "$T/home" "$D/charlie"
cd "$D"; for f in alpha.txt bravo.txt delta.txt echo.txt foxtrot.png golf.md; do printf '%s\n' "$f" > "$f"; done
head -c 3000 /dev/zero > golf.md; head -c 900 /dev/zero > bravo.txt
touch -d '2020-01-01' alpha.txt; touch -d '2021-01-01' bravo.txt; touch -d '2022-01-01' charlie
touch -d '2023-01-01' delta.txt; touch -d '2024-01-01' echo.txt; touch -d '2025-01-01' foxtrot.png; touch -d '2026-01-01' golf.md
export HOME=$T/home XDG_DATA_HOME=$T/home/.local/share GDK_BACKEND=x11 GSETTINGS_BACKEND=memory GTK_A11Y=none
LOG=$T/ammonite.log
W=/com/webaugur/Ammonite/window/1
gio set -t string "$D" metadata::ammonite-icon-view-auto-layout false
gio set -t string "$D/delta.txt" metadata::ammonite-icon-position 420,260
gio set -t string "$D/bravo.txt" metadata::ammonite-icon-position 180,340
gio set -t string "$D/echo.txt" metadata::ammonite-icon-position 433,150
gio set -t string "$D/golf.md" metadata::ammonite-icon-position 190,150
"$AMM" "$D" >>"$LOG" 2>&1 &
sleep 9
xt() { python3 - "$@" <<'PY'
import ctypes, sys, time
x11 = ctypes.CDLL("libX11.so.6"); xtst = ctypes.CDLL("libXtst.so.6")
x11.XOpenDisplay.restype = ctypes.c_void_p
d = ctypes.c_void_p(x11.XOpenDisplay(None))
for cmd in sys.argv[1:]:
    p = cmd.split()
    if p[0] == "m": xtst.XTestFakeMotionEvent(d, -1, int(p[1]), int(p[2]), 0)
    elif p[0] == "d": xtst.XTestFakeButtonEvent(d, 1, 1, 0)
    elif p[0] == "u": xtst.XTestFakeButtonEvent(d, 1, 0, 0)
    elif p[0] == "r": xtst.XTestFakeButtonEvent(d, 3, 1, 0)
    elif p[0] == "R": xtst.XTestFakeButtonEvent(d, 3, 0, 0)
    elif p[0] == "c": xtst.XTestFakeButtonEvent(d, 1, 1, 0); x11.XFlush(d); time.sleep(0.08); xtst.XTestFakeButtonEvent(d, 1, 0, 0)
    elif p[0] == "k":
        kc = x11.XKeysymToKeycode(d, {"Escape":0xff1b,"Down":0xff54,"Right":0xff53}[p[1]])
        xtst.XTestFakeKeyEvent(d, kc, 1, 0); x11.XFlush(d); time.sleep(0.05); xtst.XTestFakeKeyEvent(d, kc, 0, 0)
    elif p[0] == "s": x11.XFlush(d); time.sleep(float(p[1])); continue
    x11.XFlush(d); time.sleep(0.05)
PY
}
pos() { for f in "$D"/*; do printf '  %-12s %s\n' "$(basename "$f")" "$(gio info -a metadata::ammonite-icon-position "$f" | grep -o 'position: .*' || echo '(unset)')"; done; }
act() { gdbus call --session --dest com.webaugur.Ammonite --object-path $W --method org.gtk.Actions.Activate "view.$1" '[]' '{}' 2>&1; sleep 2; }
enabled() { gdbus call --session --dest com.webaugur.Ammonite --object-path $W --method org.gtk.Actions.DescribeAll 2>/dev/null | tr ',' '\n' | grep -E "'view.(clean-up|reset-icon|arrange|keep)" ; }
shot() { import -window root "$S/$1.png"; }

echo "== initial"; pos
echo "== action states (manual, no selection):"; enabled

echo "== View menu"
xt "m 106 18" "c"; sleep 1.5; shot view-menu
for i in 1 2 3 4 5 6; do xt "k Down"; done; xt "k Right"; sleep 1.5; shot view-menu-clean-up-by
xt "k Escape" "k Escape"; sleep 0.5

echo "== select delta.txt (rubber-band over it only)"
xt "m 850 405" "d" "m 840 415" "m 600 520" "s 0.4" "u"; sleep 1
shot selection-made
echo "== action states (manual, 1 selected):"; enabled
echo "== clean-up-selection (delta.txt at 420,260, off-grid)"; act clean-up-selection; pos; shot after-clean-up-selection
echo "== reselect delta.txt"; xt "m 850 405" "d" "m 840 415" "m 600 520" "s 0.4" "u"; sleep 1
echo "== background right-click on empty canvas with delta.txt selected"
xt "m 560 520" "r" "R"; sleep 1.5; shot background-menu-selection
xt "m 640 600" "s 1.5"; sleep 1; shot background-menu-clean-up-by
xt "k Escape"; sleep 0.5

echo "== background right-click on empty canvas (700,480)"
xt "m 700 480" "r" "R"; sleep 1.5; shot background-menu
xt "k Escape"; sleep 0.5

echo "== clean-up"; act clean-up; pos; shot after-clean-up

echo "== clean-up-by-size"; act clean-up-by-size; pos; shot after-clean-up-by-size
echo "== clean-up-by-type"; act clean-up-by-type; pos
echo "== clean-up-by-date"; act clean-up-by-date; pos; shot after-clean-up-by-date
echo "== clean-up-by-name"; act clean-up-by-name; pos
echo "== reset-icon-positions"; act reset-icon-positions; pos; shot after-reset

echo "== turn manual off; action states:"
gdbus call --session --dest com.webaugur.Ammonite --object-path $W --method org.gtk.Actions.SetState "view.arrange-manually" '<false>' '{}' >/dev/null; sleep 2
enabled
xt "m 700 480" "r" "R"; sleep 1.5; shot background-menu-auto-grid
xt "k Escape"; sleep 0.5

gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite --method org.gtk.Actions.Activate kill '[]' '{}' >/dev/null
sleep 3
echo "== criticals/warnings from ammonite:"
grep -E "CRITICAL|WARNING|Gtk-|GLib-" "$LOG" | grep -v prefer-dark | sort | uniq -c | head -20
echo "(end)"
