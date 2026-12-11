#!/bin/bash
# Phase 3 smoke test: GNOME 2 manual (freeform) icon layout canvas.
#   dbus-run-session -- xvfb-run -a -s "-screen 0 1600x1000x24" bash NOTES/phase3-canvas-smoke.sh [interact DRAGX DRAGY TOX TOY RBX1 RBY1 RBX2 RBY2 VIEWX VIEWY ITEMX ITEMY]
# Seeds a 6-item folder with manual layout, two stored positions and a folder
# pattern, launches the installed Ammonite, screenshots it, optionally drives a
# drag, a rubberband and View > Clean Up by Name with XTEST, then prints the metadata.
AMM=/home/user/.local/opt/ammonite/bin/ammonite
NOTES=/home/user/Documents/Grok_Automation/Ammonite/NOTES
SHOT=$NOTES/screenshots/phase3-freeform-canvas.png
T=/tmp/ammonite-phase3
D=$T/Canvas
rm -rf "$T"; mkdir -p "$T/home" "$D/charlie" "$D/golf"
for f in alpha.txt bravo.txt delta.txt echo.txt; do echo "$f" > "$D/$f"; done
export HOME=$T/home XDG_DATA_HOME=$T/home/.local/share GDK_BACKEND=x11 GSETTINGS_BACKEND=memory GTK_A11Y=none
LOG=$T/ammonite.log
PAT=/home/user/.local/opt/ammonite/share/ammonite/patterns/blue_ridge.png
gio set -t string "$D" metadata::ammonite-icon-view-auto-layout false
gio set -t string "$D" metadata::ammonite-background-image "file://$PAT"
gio set -t string "$D/delta.txt" metadata::ammonite-icon-position 420,260
gio set -t string "$D/bravo.txt" metadata::ammonite-icon-position 180,340
"$AMM" "$D" >>"$LOG" 2>&1 &
sleep 14
import -window root "$SHOT" && echo "screenshot: $SHOT"
# XTEST input: xt "m X Y" "d" "u" "c" "s SECS" ...  (m=move, d/u=button 1, c=click)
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
    elif p[0] == "c": xtst.XTestFakeButtonEvent(d, 1, 1, 0); x11.XFlush(d); time.sleep(0.08); xtst.XTestFakeButtonEvent(d, 1, 0, 0)
    elif p[0] == "s": x11.XFlush(d); time.sleep(float(p[1])); continue
    x11.XFlush(d); time.sleep(0.05)
PY
}
pos() { for f in "$D"/*; do echo "  $(basename "$f"): $(gio info -a metadata::ammonite-icon-position "$f" | grep -o 'position: .*')"; done; }
if [ "$1" = interact ]; then
    # Drag one icon: press at $2,$3 (root coords), move in steps to $4,$5, release.
    xt "m $2 $3" "s 0.3" "d" "s 0.2" "m $(( $2 + 8 )) $(( $3 + 8 ))" "s 0.1" "m $(( ($2 + $4) / 2 )) $(( ($3 + $5) / 2 ))" "s 0.1" "m $4 $5" "s 0.3" "u"
    sleep 2
    import -window root "$NOTES/screenshots/phase3-freeform-dragged.png"
    echo "after drag:"; pos
    # Rubberband over empty canvas from $6,$7 to $8,$9 (selects what it crosses).
    if [ -n "$9" ]; then
        xt "m $6 $7" "s 0.3" "d" "s 0.2" "m $(( $6 + 10 )) $(( $7 + 10 ))" "s 0.1" "m $8 $9" "s 0.4"
        import -window root "$NOTES/screenshots/phase3-rubberband.png"
        xt "u"; sleep 1
    fi
    # View menu at ${10},${11}; then the Clean Up by Name item at ${12},${13}.
    if [ -n "${11}" ]; then
        xt "m ${10} ${11}" "c"; sleep 1.5
        import -window root "$NOTES/screenshots/phase3-view-menu.png"
        if [ -n "${13}" ]; then xt "m ${12} ${13}" "c"; sleep 3
            import -window root "$NOTES/screenshots/phase3-cleaned-up.png"; fi
    fi
fi
echo "metadata:"
gio info -a metadata::ammonite-icon-view-auto-layout "$D" | grep metadata
pos
gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite --method org.gtk.Actions.Activate quit [] {} >/dev/null
sleep 3
echo "criticals/warnings from ammonite:"
grep -E "CRITICAL|WARNING|Gtk-|GLib-" "$LOG" | grep -v prefer-dark | sort | uniq -c | head -20
echo "(end)"
