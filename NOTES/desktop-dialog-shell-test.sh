#!/bin/bash
BIN=$1; TAG=$2
T=/tmp/pictor-gs-$TAG
if [ -z "$INNER" ]; then
  rm -rf $T; mkdir -p $T/bin $T/data/gnome-shell/extensions $T/config $T/cache $T/home/Desktop
  export XDG_DATA_HOME=$T/data XDG_CONFIG_HOME=$T/config XDG_CACHE_HOME=$T/cache HOME=$T/home
    unset DCONF_PROFILE GSETTINGS_BACKEND
  INNER=1 exec dbus-run-session -- "$0" "$@"
fi
touch $T/home/Desktop/foo.txt
printf '#!/bin/sh\nexec %s "$@"\n' "$BIN" > $T/bin/ammonite-shell; chmod +x $T/bin/ammonite-shell
E=$T/data/gnome-shell/extensions
cp -r /home/user/Documents/Grok_Automation/Ammonite/extensions/ammonite-desktop@webaugur.com $E/
sed -i "s#^const SYSTEM_SHELL_BINARY = .*#const SYSTEM_SHELL_BINARY = '/nonexistent/ammonite-shell';#" $E/ammonite-desktop@webaugur.com/extension.js
mkdir -p $E/ammdbg@test
cat > $E/ammdbg@test/metadata.json <<'J'
{"uuid":"ammdbg@test","name":"dbg","description":"dbg","shell-version":["50"]}
J
sed "s#__T__#$T#g" > $E/ammdbg@test/extension.js <<'J'
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
function dump(tag) {
  console.log('AMMDBG == ' + tag);
  const tab = global.display.get_tab_list(Meta.TabList.NORMAL, null).map(w => w.get_title());
  console.log('AMMDBG tab_list=' + JSON.stringify(tab));
  const actors = global.get_window_actors().map(a => a.get_meta_window().get_title());
  console.log('AMMDBG window_actors(filtered)=' + JSON.stringify(actors));
  for (const w of global.display.list_all_windows()) {
    const r = w.get_frame_rect(); const tf = w.get_transient_for();
    console.log('AMMDBG win title=' + JSON.stringify(w.get_title()) + ' type=' + w.get_window_type() + ' transient_for=' + (tf ? JSON.stringify(tf.get_title()) : 'NULL') + ' modal=' + w.is_attached_dialog() + ' above=' + w.is_above() + ' skip_taskbar=' + w.is_skip_taskbar() + ' rect=' + [r.x, r.y, r.width, r.height] + ' layer=' + w.get_layer?.());
  }
  const stack = global.display.sort_windows_by_stacking(global.display.list_all_windows()).map(w => w.get_title());
  console.log('AMMDBG stacking(bottom->top)=' + JSON.stringify(stack));
}
export default class Dbg extends Extension {
  enable() {
    const t = (ms, f) => GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => { try { f(); } catch (e) { console.log('AMMDBG ERROR ' + e + e.stack); } return GLib.SOURCE_REMOVE; });
    t(14000, () => dump('before properties'));
    t(15000, () => GLib.spawn_command_line_async('gdbus call --session --dest com.webaugur.Ammonite.Desktop --object-path /com/webaugur/Ammonite/Desktop/window/1 --method org.gtk.Actions.Activate view.properties [] {}'));
    t(20000, () => dump('properties opened'));
    t(21000, () => { for (const w of global.display.list_all_windows()) if (!(w.get_title() || '').startsWith('@!ammonite-desktop') && w.get_window_type() !== Meta.WindowType.DESKTOP && w.get_title() === 'Properties') w.move_frame(true, 300, 200); });
    t(23000, () => dump('after dragging properties (move_frame to 300,200)'));
    t(24000, () => console.log('AMMDBG done'));
  }
  disable() {}
}
J
case "$XDG_CONFIG_HOME" in /tmp/pictor-gs-*) ;; *) echo UNSAFE; exit 1;; esac
gsettings set org.gnome.shell enabled-extensions "['ammonite-desktop@webaugur.com','ammdbg@test']"
gsettings set org.gnome.shell disable-user-extensions false; gsettings set org.gnome.shell disabled-extensions "[]"
PATH=$T/bin:$PATH gnome-shell --headless --virtual-monitor 1280x800 > $T/shell.log 2>&1 &
SP=$!
for i in $(seq 1 60); do grep -q "AMMDBG done" $T/shell.log && break; sleep 1; done
kill $SP; sleep 2; kill -9 $SP 2>/dev/null
grep -E "AMMDBG|JS ERROR|Gtk-CRITICAL|GLib-CRITICAL|Adwaita-CRITICAL" $T/shell.log

