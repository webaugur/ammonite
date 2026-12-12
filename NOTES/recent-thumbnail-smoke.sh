#!/bin/bash
# Recent thumbnail smoke test (isolated): a recent:// item whose target file://
# image has no cached thumbnail must get a valid thumbnail saved for the TARGET
# file:// URI, and no failure marker keyed on the recent:/// URI.
#   bash NOTES/recent-thumbnail-smoke.sh [AMMONITE_BINARY] [LABEL]
# Everything (HOME, XDG_*, the D-Bus session bus, X display) is private under
# /tmp/pictor-thumb-<label>; the live desktop, dconf and caches are untouched.
AMM="${1:-/home/user/Documents/Grok_Automation/Ammonite/_build/src/ammonite-shell}"
LABEL="${2:-patched}"
T=/tmp/pictor-thumb-$LABEL
rm -rf "$T"; mkdir -p "$T/home" "$T/config" "$T/cache" "$T/data" "$T/runtime" "$T/pics"
chmod 700 "$T/runtime"
export HOME=$T/home XDG_CONFIG_HOME=$T/config XDG_CACHE_HOME=$T/cache XDG_DATA_HOME=$T/data \
       XDG_RUNTIME_DIR=$T/runtime GSETTINGS_BACKEND=memory GDK_BACKEND=x11 GTK_A11Y=none
unset WAYLAND_DISPLAY DISPLAY DBUS_SESSION_BUS_ADDRESS
IMG="$T/pics/Screenshot From 2026-12-12 03-00-00.png"
python3 - "$IMG" "$XDG_DATA_HOME/recently-used.xbel" <<'PY'
import sys, urllib.parse, datetime
from PIL import Image, ImageDraw
img, xbel = sys.argv[1], sys.argv[2]
im = Image.new("RGB", (800, 500), (30, 90, 160)); d = ImageDraw.Draw(im)
d.rectangle((100, 100, 700, 400), fill=(240, 200, 40)); im.save(img)
uri = "file://" + urllib.parse.quote(img)
now = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.000000Z")
open(xbel, "w").write(f'''<?xml version="1.0" encoding="UTF-8"?>
<xbel version="1.0" xmlns:bookmark="http://www.freedesktop.org/standards/desktop-bookmarks" xmlns:mime="http://www.freedesktop.org/standards/shared-mime-info">
  <bookmark href="{uri}" added="{now}" modified="{now}" visited="{now}">
    <info><metadata owner="http://freedesktop.org">
      <mime:mime-type type="image/png"/>
      <bookmark:applications><bookmark:application name="test" exec="&apos;test %u&apos;" modified="{now}" count="1"/></bookmark:applications>
    </metadata></info>
  </bookmark>
</xbel>
''')
PY
URI="file://$(python3 -c 'import sys,urllib.parse;print(urllib.parse.quote(sys.argv[1]))' "$IMG")"
HASH=$(printf '%s' "$URI" | md5sum | cut -d' ' -f1)
dbus-daemon --session --address="unix:path=$T/bus" --fork --print-pid > "$T/bus.pid"
export DBUS_SESSION_BUS_ADDRESS="unix:path=$T/bus"
echo "bus: $DBUS_SESSION_BUS_ADDRESS (pid $(cat "$T/bus.pid"))"
echo "recent:/// before:"; gio list -a standard::target-uri,thumbnail::path,thumbnail::failed recent:/// | sed 's/^/  /'
xvfb-run -a -s "-screen 0 1400x900x24" bash -c '
  "$0" recent:/// >>"$1/ammonite.log" 2>&1 &
  sleep 18
  import -window root "$1/shot.png"
  gdbus call --session --dest com.webaugur.Ammonite --object-path /com/webaugur/Ammonite \
    --method org.gtk.Actions.Activate quit [] {} >/dev/null 2>&1
  sleep 2' "$AMM" "$T"
echo "recent:/// after:"; gio list -a standard::target-uri,thumbnail::path,thumbnail::is-valid,thumbnail::failed recent:/// | sed 's/^/  /'
pkill -f "gvfsd.*$T" 2>/dev/null
kill "$(cat "$T/bus.pid")" 2>/dev/null
echo "target URI: $URI"
python3 - "$XDG_CACHE_HOME/thumbnails" "$HASH" "$URI" <<'PY'
import sys, os, glob
from PIL import Image
base, h, uri = sys.argv[1:]
ok = False
for p in sorted(glob.glob(f"{base}/*/{h}.png")):
    im = Image.open(p); info = im.info
    good = info.get("Thumb::URI") == uri and "fail" not in p and max(im.size) > 1
    ok = ok or good
    print(f"  {os.path.relpath(p, base)} size={im.size} Thumb::URI={info.get('Thumb::URI')} {'VALID' if good else ''}")
fails = [Image.open(p).info.get("Thumb::URI", "") for p in glob.glob(f"{base}/fail/*/*.png")]
recent_fails = [u for u in fails if u.startswith("recent:///")]
print(f"  fail markers: {len(fails)} total, {len(recent_fails)} for recent:/// {recent_fails}")
print("RESULT:", "PASS" if ok and not recent_fails else "FAIL")
PY
echo "screenshot: $T/shot.png"
echo "criticals/warnings:"; grep -E "CRITICAL|WARNING" "$T/ammonite.log" | grep -v prefer-dark | sort | uniq -c | head
