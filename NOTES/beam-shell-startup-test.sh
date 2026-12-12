#!/bin/bash
# Nested headless GNOME Shell 50 check of the ammonite-desktop login-animation
# override (isolated XDG dirs + private D-Bus; never touches the live session).
#   bash NOTES/beam-shell-startup-test.sh [true|false]
REPO=/home/user/Documents/Grok_Automation/Ammonite
SKIP=$1; [ -z "$SKIP" ] && SKIP=true
T=/tmp/pictor-beam/gs-$SKIP
if [ -z "$INNER" ]; then
  rm -rf $T; mkdir -p $T/bin $T/data/gnome-shell/extensions $T/config $T/cache $T/home/Desktop
  export XDG_DATA_HOME=$T/data XDG_CONFIG_HOME=$T/config XDG_CACHE_HOME=$T/cache HOME=$T/home
  unset DCONF_PROFILE GSETTINGS_BACKEND
  INNER=1 exec dbus-run-session -- "$0" "$@"
fi
case "$XDG_CONFIG_HOME" in /tmp/pictor-beam/gs-*) ;; *) echo UNSAFE; exit 1;; esac
export GSETTINGS_SCHEMA_DIR=$REPO/_build/data
touch $T/home/Desktop/foo.txt $T/home/Desktop/bar.txt
printf '#!/bin/sh\necho "$(date +%%T.%%N) pw-play $*" >> %s/sound.log\n' "$T" > $T/bin/pw-play; chmod +x $T/bin/pw-play
printf '#!/bin/sh\nexec env AMMONITE_BEAM_SOUND=%s/data/sounds/ammonite-transporter-beam.oga %s/_build/src/ammonite-shell "$@"\n' "$REPO" "$REPO" > $T/bin/ammonite-shell; chmod +x $T/bin/ammonite-shell
E=$T/data/gnome-shell/extensions
cp -r $REPO/extensions/ammonite-desktop@webaugur.com $E/
sed -i "s#^const SYSTEM_SHELL_BINARY = .*#const SYSTEM_SHELL_BINARY = '/nonexistent/ammonite-shell';#" $E/ammonite-desktop@webaugur.com/extension.js
mkdir -p $E/ammdbg@test
echo '{"uuid":"ammdbg@test","name":"dbg","description":"dbg","shell-version":["50"]}' > $E/ammdbg@test/metadata.json
cat > $E/ammdbg@test/extension.js <<'J'
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
const lm = Main.layoutManager;
const st = tag => console.log('AMMDBG ' + tag + ' t=' + (GLib.get_monotonic_time() / 1000 | 0) + 'ms startingUp=' + lm._startingUp + ' scale=' + lm.uiGroup.scale_x.toFixed(3) + ' opacity=' + lm.uiGroup.opacity + ' zoomRunning=' + !!lm.uiGroup.get_transition('scale-x'));
export default class Dbg extends Extension {
  enable() {
    st('dbg-enable');
    lm.connect('startup-prepared', () => st('startup-prepared'));
    lm.connect('startup-complete', () => st('startup-complete'));
    let n = 0;
    GLib.timeout_add(GLib.PRIORITY_DEFAULT, 50, () => { st('poll'); return ++n < 30; });
    GLib.timeout_add(GLib.PRIORITY_DEFAULT, 9000, () => { console.log('AMMDBG done'); return false; });
  }
  disable() {}
}
J
gsettings set org.gnome.shell start-in-overview false
gsettings set com.webaugur.ammonite.preferences desktop-skip-shell-startup-animation $SKIP
gsettings set org.gnome.shell enabled-extensions "['ammonite-desktop@webaugur.com','ammdbg@test']"
gsettings set org.gnome.shell disable-user-extensions false; gsettings set org.gnome.shell disabled-extensions "[]"
PATH=$T/bin:$PATH gnome-shell --headless --virtual-monitor 1280x800 > $T/shell.log 2>&1 &
SP=$!
for i in $(seq 1 40); do grep -q "AMMDBG done" $T/shell.log && break; sleep 1; done
kill $SP; sleep 2; kill -9 $SP 2>/dev/null
grep -E "AMMDBG|Ammonite Desktop|JS ERROR|Gtk-CRITICAL|GLib-CRITICAL" $T/shell.log | grep -v 'AMMDBG poll.*startingUp=false' | head -40
echo "--- sound"; cat $T/sound.log 2>/dev/null
