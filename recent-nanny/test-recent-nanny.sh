#!/usr/bin/env bash
# Smoke test for ammonite-recent-nanny on synthetic data in /tmp/recent-nanny-test.
# Never touches the real ~/.local/share/recently-used.xbel.
set -euo pipefail
N="${1:-$(dirname "$0")/ammonite-recent-nanny}"
T=/tmp/recent-nanny-test/synthetic
rm -rf "$T"; mkdir -p "$T/data" "$T/files" "$T/rt" "$T/cfg/ammonite"
export XDG_RUNTIME_DIR="$T/rt" XDG_CONFIG_HOME="$T/cfg" XDG_DATA_HOME="$T/data"
unset MAX_ENTRIES MAX_AGE_DAYS DROP_REMOTE SKIP_STAT_PREFIXES DEBOUNCE_SECONDS || true

python3 - "$T" <<'PY'
import sys, os, datetime as dt, urllib.parse
T = sys.argv[1]
now = dt.datetime.now(dt.timezone.utc)
def iso(d): return (now - dt.timedelta(days=d)).strftime("%Y-%m-%dT%H:%M:%S.%fZ")
def uri(p): return "file://" + urllib.parse.quote(p)
entries = []  # (href, age_days)
for i in range(120):  # existing local files, ages 0..~12 days
    p = f"{T}/files/keep {i}.txt"; open(p, "w").close()
    entries.append((uri(p), i / 10))
for i in range(5):    # missing local files
    entries.append((uri(f"{T}/files/gone-{i}.txt"), 1))
for i in range(4):    # older than 30 days but existing
    p = f"{T}/files/old-{i}.txt"; open(p, "w").close()
    entries.append((uri(p), 31 + i))
remote = ["smb://server/share/a.txt", "sftp://host/b.txt", "dav://host/c", "burn:///", "cdda://sr0/track%201", "mtp://[usb]/d"]
for r in remote:
    entries.append((r, 1))
entries.append((uri("/run/media/nonexistent-user/NOPE/x.txt"), 1))  # unmounted prefix
entries.append((uri("/mnt/definitely-not-mounted-xyz/y.txt"), 1))
out = ['<?xml version="1.0" encoding="UTF-8"?>', '<xbel version="1.0"',
       '      xmlns:bookmark="http://www.freedesktop.org/standards/desktop-bookmarks"',
       '      xmlns:mime="http://www.freedesktop.org/standards/shared-mime-info"', '>']
for h, age in entries:
    t = iso(age)
    out += [f'  <bookmark href="{h}" added="{t}" modified="{t}" visited="{t}">', '    <info>',
            '      <metadata owner="http://freedesktop.org">', '        <bookmark:applications>',
            f'          <bookmark:application name="test" exec="&apos;test %u&apos;" modified="{t}" count="1"/>',
            '        </bookmark:applications>', '      </metadata>', '    </info>', '  </bookmark>']
out.append('</xbel>')
open(f"{T}/data/recently-used.xbel", "w").write("\n".join(out) + "\n")
print("synthetic entries:", len(entries))
PY
X="$T/data/recently-used.xbel"
fail() { echo "FAIL: $*"; exit 1; }

H0=$(sha256sum "$X"); "$N" --dry-run > "$T/dry.txt"; cat "$T/dry.txt"
[ "$H0" = "$(sha256sum "$X")" ] || fail "dry-run modified the file"
grep -q "total 137 -> kept 100; dropped missing 5, too-old 4, remote 6, unmounted 2, capped 20" "$T/dry.txt" || fail "unexpected dry-run counts"
echo "PASS dry-run counts and no modification"

"$N" --force
python3 - "$X" "$T" <<'PY'
import sys, os, xml.etree.ElementTree as ET, urllib.parse, datetime as dt
X, T = sys.argv[1], sys.argv[2]
r = ET.parse(X).getroot()
bms = r.findall("bookmark")
assert len(bms) == 100, len(bms)
hrefs = [b.get("href") for b in bms]
assert all(h.startswith("file://") for h in hrefs), "remote left"
assert not any("/run/media/" in h or "/mnt/" in h for h in hrefs), "unmounted left"
for h in hrefs:
    assert os.path.exists(urllib.parse.unquote(urllib.parse.urlsplit(h).path)), h
now = dt.datetime.now(dt.timezone.utc)
ts = [max(dt.datetime.fromisoformat(b.get(a).replace("Z", "+00:00")) for a in ("modified", "visited", "added")) for b in bms]
assert all((now - t).days < 30 for t in ts), "old left"
assert ts == sorted(ts, reverse=True), "not newest-first"
assert urllib.parse.unquote(hrefs[0]).endswith("keep 0.txt"), hrefs[0]
assert oct(os.stat(X).st_mode & 0o777) == "0o600", oct(os.stat(X).st_mode)
print("PASS output valid XML, 100 newest existing local entries, newest-first, mode 0600")
PY
sleep 1
M1=$(stat -c %y "$X"); S1=$(sha256sum "$X")
"$N" --force --verbose
[ "$M1" = "$(stat -c %y "$X")" ] && [ "$S1" = "$(sha256sum "$X")" ] || fail "second run rewrote the file"
echo "PASS second run is a no-op (mtime and content unchanged)"

# debounce: an immediate non-force run is skipped even if the file changed
echo x >> "$T/files/keep 0.txt"
"$N" --verbose 2>&1 | grep -q debounce && echo "PASS debounce skips rapid reruns" || fail "debounce"
"$N" --force --verbose >/dev/null 2>&1

# config file override
printf 'MAX_ENTRIES=10\n' > "$T/cfg/ammonite/recent-nanny.conf"
"$N" --force --verbose 2>&1 | tail -1
[ "$(grep -c '<bookmark ' "$X")" = 10 ] || fail "config MAX_ENTRIES"
echo "PASS config file MAX_ENTRIES=10 applied"
rm "$T/cfg/ammonite/recent-nanny.conf"

# missing / empty file exit 0
rm "$X"; "$N" --force; echo "PASS missing file exits $?"
: > "$X"; "$N" --force; echo "PASS empty file exits $?"
[ ! -s "$X" ] || fail "empty file modified"
echo ALL_PASS
