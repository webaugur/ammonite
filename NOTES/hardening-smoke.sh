#!/bin/bash
# Ammonite hardening smoke test (issues #1-#4 D-Bus/lifetime checks). Run as:
#   dbus-run-session -- xvfb-run -a -s "-screen 0 1600x1000x24" bash NOTES/hardening-smoke.sh
# Shutdown uses the app "kill" action (g_application_quit), because app "quit" only closes
# windows and Ammonite stays resident (desktop window) in this Xvfb session.
AMM=/home/user/.local/opt/ammonite/bin/ammonite
T=/tmp/ammonite-hardening-smoke
rm -rf "$T"; mkdir -p "$T/home" "$T/A"
for i in 1 2 3; do echo x > "$T/A/file$i.txt"; done
export HOME=$T/home XDG_DATA_HOME=$T/home/.local/share GDK_BACKEND=x11 GSETTINGS_BACKEND=memory        AMMONITE_CLAIM_FILEMANAGER1=1 G_DEBUG=fatal-criticals
LOG=$T/ammonite.log
APP=com.webaugur.Ammonite
FO=/com/webaugur/Ammonite/FileOperations2
call() { gdbus call --session "$@" 2>&1; }
alive() { pgrep -f "^$AMM" >/dev/null && echo alive || echo exited; }
start() { "$AMM" "$T/A" >>"$LOG" 2>&1 & APID=$!; sleep 5; echo "   started: $(alive) pid=$APID"; }
stop() { call --dest $APP --object-path /com/webaugur/Ammonite --method org.gtk.Actions.Activate kill [] {} >/dev/null; sleep 2; wait $APID; echo "   $1: exit status $? (0 = clean, >128 = crash/abort)"; sleep 1; }

echo "== start 1"; start
echo "== #2 GetResultMetas, exact + non-canonical (./) IDs"
call --dest $APP --object-path /com/webaugur/Ammonite/SearchProvider --method org.gnome.Shell.SearchProvider2.GetResultMetas "['file://$T/A/file1.txt', 'file://$T/A/./file2.txt']"
echo "   after call: $(alive)"
echo "== #1 GetResultMetas again on already-loaded files (sync ready path), then shutdown"
call --dest $APP --object-path /com/webaugur/Ammonite/SearchProvider --method org.gnome.Shell.SearchProvider2.GetResultMetas "['file://$T/A/file3.txt']" | cut -c1-160
stop "#1 shutdown"

echo "== start 2"; start
echo "== #3 ShowItemProperties empty list"
call --dest org.freedesktop.FileManager1 --object-path /org/freedesktop/FileManager1 --method org.freedesktop.FileManager1.ShowItemProperties "[]" ""
echo "   windows:"; xwininfo -root -tree | grep -c '"A"'
stop "#3 shutdown after empty list"

echo "== start 3"; start
echo "== #3 ShowItemProperties real file"
call --dest org.freedesktop.FileManager1 --object-path /org/freedesktop/FileManager1 --method org.freedesktop.FileManager1.ShowItemProperties "['file://$T/A/file1.txt']" ""
sleep 2; echo "   properties windows: $(xwininfo -root -tree | grep -ci properties)"
stop "#3 shutdown with properties open"

echo "== start 4"; start
echo "== #4 Undo x2 and Redo with nothing to undo"
for m in Undo Undo Redo; do call --dest $APP --object-path $FO --method org.gnome.Nautilus.FileOperations2.$m "@a{sv} {}"; done
stop "#4 shutdown after no-op undo/redo"

echo "== start 5"; start
echo "== #4 real undo via D-Bus: TrashURIs, wait, then Undo"
call --dest $APP --object-path $FO --method org.gnome.Nautilus.FileOperations2.TrashURIs "['file://$T/A/file1.txt']" "@a{sv} {}"
sleep 5; echo "   A after trash: $(ls $T/A | tr '
' ' ')"
call --dest $APP --object-path $FO --method org.gnome.Nautilus.FileOperations2.Undo "@a{sv} {}"
sleep 5; echo "   A after undo:  $(ls $T/A | tr '
' ' ')"
stop "#4 shutdown after real undo"
echo "== log criticals/warnings (fatal-criticals was on):"
grep -E "CRITICAL|WARNING|GLib-|Gtk-" "$LOG" | grep -v -e prefer-dark -e Localsearch -e localsearch | sort | uniq -c
echo "(end)"
