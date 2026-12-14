#!/usr/bin/env bash
# Publish ammonite-shell, ammonite-replace-nautilus, ammonite-purge-nautilus, ammonite-desktop, ammonite-recent-nanny, ammonite-shell-all, ammonite-chrome and gnome-shell-extension-top-menubar .deb(s) as a GPG-signed APT repo on the gh-pages branch.
# Usage: packaging/publish-apt.sh [--push] [deb ...]
#   default debs: newest packaging/out/ammonite-shell_*_amd64.deb and
#   newest packaging/out/ammonite-replace-nautilus_*_all.deb and
#   newest packaging/out/ammonite-purge-nautilus_*_all.deb and
#   newest packaging/out/ammonite-desktop_*_all.deb and
#   newest packaging/out/ammonite-recent-nanny_*_all.deb and
#   newest packaging/out/ammonite-shell-all_*_all.deb and
#   newest ../ammonite-chrome/packaging/out/ammonite-chrome_*_amd64.deb and
#   newest ../gnome-top-menubar/packaging/out/gnome-shell-extension-top-menubar_*_all.deb
# Builds the repo in a temporary git worktree (../ammonite-gh-pages) and commits.
# Pass --push to also push gh-pages to origin.
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
PUSH=0
if [ "${1:-}" = "--push" ]; then PUSH=1; shift; fi
KEYID="${AMMONITE_APT_KEY:-Ammonite APT Repository <ammonite@webaugur.com>}"
WT="${AMMONITE_PAGES_WORKTREE:-$(dirname "$REPO")/ammonite-gh-pages}"
SUITE=stable

if [ $# -gt 0 ]; then DEBS=("$@"); else
  DEBS=("$(ls -t "$REPO"/packaging/out/ammonite-shell_*_amd64.deb | head -1)"
        "$(ls -t "$REPO"/packaging/out/ammonite-replace-nautilus_*_all.deb | head -1)"
        "$(ls -t "$REPO"/packaging/out/ammonite-purge-nautilus_*_all.deb | head -1)"
        "$(ls -t "$REPO"/packaging/out/ammonite-desktop_*_all.deb | head -1)"
        "$(ls -t "$REPO"/packaging/out/ammonite-recent-nanny_*_all.deb | head -1)"
        "$(ls -t "$REPO"/packaging/out/ammonite-shell-all_*_all.deb | head -1)"
        "$(ls -t "$(dirname "$REPO")"/ammonite-chrome/packaging/out/ammonite-chrome_*_amd64.deb | head -1)"
        "$(ls -t "$(dirname "$REPO")"/gnome-top-menubar/packaging/out/gnome-shell-extension-top-menubar_*_all.deb | head -1)")
fi

# Create the signing key if missing (no passphrase, kept only in this user's keyring).
if ! gpg --list-secret-keys "$KEYID" >/dev/null 2>&1; then
  gpg --batch --pinentry-mode loopback --passphrase '' --quick-generate-key \
    "$KEYID" ed25519 sign never
fi
FPR="$(gpg --with-colons --fingerprint --list-secret-keys "$KEYID" | awk -F: '/^fpr:/ {print $10; exit}')"
echo "Signing key: $FPR"

cd "$REPO"
git fetch -q origin gh-pages 2>/dev/null || true
if [ ! -d "$WT" ]; then
  if git show-ref --verify --quiet refs/heads/gh-pages; then
    git worktree add "$WT" gh-pages
  elif git show-ref --verify --quiet refs/remotes/origin/gh-pages; then
    git worktree add -b gh-pages "$WT" origin/gh-pages
  else
    git worktree add --detach "$WT" HEAD
    git -C "$WT" checkout --orphan gh-pages
    git -C "$WT" rm -rfq . >/dev/null 2>&1 || true
    find "$WT" -mindepth 1 -maxdepth 1 ! -name .git -exec rm -rf {} +
  fi
fi

cd "$WT"
git symbolic-ref -q HEAD | grep -qx refs/heads/gh-pages || git checkout -q gh-pages
# regenerate repo contents, keep .git
find . -mindepth 1 -maxdepth 1 ! -name .git -exec rm -rf {} +
mkdir -p "dists/$SUITE/main/binary-amd64"
for d in "${DEBS[@]}"; do
  pkgname="$(dpkg-deb -f "$d" Package)"
  mkdir -p "pool/main/a/$pkgname"
  cp "$d" "pool/main/a/$pkgname/"
done

gpg --batch --yes --export "$FPR" > ammonite-archive-keyring.gpg
gpg --batch --yes --armor --export "$FPR" > ammonite-archive-keyring.asc

dpkg-scanpackages --multiversion pool /dev/null > "dists/$SUITE/main/binary-amd64/Packages" 2>/dev/null
gzip -9nc "dists/$SUITE/main/binary-amd64/Packages" > "dists/$SUITE/main/binary-amd64/Packages.gz"

python3 - "$SUITE" <<'PY'
import hashlib, os, sys
from datetime import datetime, timezone
suite = sys.argv[1]
base = f"dists/{suite}"
files = []
for root, _, names in os.walk(base):
    for n in names:
        if n in ("Release", "Release.gpg", "InRelease"):
            continue
        files.append(os.path.relpath(os.path.join(root, n), base))
files.sort()
out = ["Origin: Ammonite", "Label: Ammonite", f"Suite: {suite}", f"Codename: {suite}",
       "Architectures: amd64", "Components: main",
       f"Date: {datetime.now(timezone.utc).strftime('%a, %d %b %Y %H:%M:%S UTC')}",
       "Description: Ammonite APT repository (ammonite-shell, ammonite-replace-nautilus, ammonite-purge-nautilus, ammonite-desktop, ammonite-recent-nanny, ammonite-shell-all, ammonite-chrome, gnome-shell-extension-top-menubar)"]
for algo, h in (("MD5Sum", "md5"), ("SHA256", "sha256")):
    out.append(f"{algo}:")
    for f in files:
        data = open(os.path.join(base, f), "rb").read()
        out.append(f" {hashlib.new(h, data).hexdigest()} {len(data):8d} {f}")
open(os.path.join(base, "Release"), "w").write("\n".join(out) + "\n")
PY

gpg --batch --yes --pinentry-mode loopback --passphrase '' --local-user "$FPR" \
  --armor --detach-sign -o "dists/$SUITE/Release.gpg" "dists/$SUITE/Release"
gpg --batch --yes --pinentry-mode loopback --passphrase '' --local-user "$FPR" \
  --clearsign -o "dists/$SUITE/InRelease" "dists/$SUITE/Release"

DEBNAME="$(basename "${DEBS[0]}")"
cat > index.html <<EOF
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Ammonite APT repository</title>
<style>
body { font-family: system-ui, sans-serif; max-width: 52rem; margin: 2rem auto; padding: 0 1rem; line-height: 1.5; }
pre { background: #f4f1ea; padding: 1rem; overflow-x: auto; border-radius: 6px; }
</style>
</head>
<body>
<h1>Ammonite APT repository</h1>
<p><a href="https://github.com/webaugur/ammonite">Ammonite</a> is a fork of GNOME Files (Nautilus)
that restores the classic GNOME 2 spatial file manager. The package is <code>ammonite-shell</code>
and installs <code>/usr/bin/ammonite-shell</code> side by side with stock Nautilus.</p>
<h2>Install on Ubuntu (amd64)</h2>
<pre>sudo install -d -m 0755 /etc/apt/keyrings
curl -fsSL https://webaugur.github.io/ammonite/ammonite-archive-keyring.gpg | sudo tee /etc/apt/keyrings/ammonite-archive-keyring.gpg &gt;/dev/null
echo "deb [arch=amd64 signed-by=/etc/apt/keyrings/ammonite-archive-keyring.gpg] https://webaugur.github.io/ammonite stable main" | sudo tee /etc/apt/sources.list.d/ammonite.list
sudo apt update
sudo apt install ammonite-shell</pre>
<p>Then start it with <code>ammonite-shell</code>, or from the <strong>Ammonite</strong> launcher.</p>
<h2>Optional: use Ammonite instead of Nautilus</h2>
<p><code>ammonite-replace-nautilus</code> uses <code>dpkg-divert</code> so stock Nautilus stays installed
but <code>/usr/bin/nautilus</code>, the Files launcher, the folder handler and the
<code>org.freedesktop.FileManager1</code> / <code>org.gnome.Nautilus</code> D-Bus services start Ammonite.
Removing it restores stock Nautilus.</p>
<pre>sudo apt install ammonite-replace-nautilus
sudo apt remove ammonite-replace-nautilus   # back to stock Nautilus</pre>
<p><code>ammonite-purge-nautilus</code> fully replaces stock Nautilus through APT: it removes the
<code>nautilus</code> package (<code>Conflicts</code>/<code>Replaces</code>) and <code>Provides: nautilus</code>, so
<code>ubuntu-desktop-minimal</code> and <code>xdg-desktop-portal-gnome</code> stay installed. The same launcher,
folder handler and D-Bus services start Ammonite. The two addons conflict with each other.
To go back, reinstall <code>nautilus</code> (APT removes this package).</p>
<pre>sudo apt install ammonite-purge-nautilus
sudo apt install nautilus                  # back to stock Nautilus</pre>
<h2>Optional: Ammonite on the desktop (replaces DING)</h2>
<p><code>ammonite-desktop</code> ships the <code>ammonite-desktop@webaugur.com</code> GNOME Shell 50 extension, which runs
<code>ammonite-shell --desktop</code> and pins its transparent <code>~/Desktop</code> window to the desktop layer: the same
freeform icon canvas, Clean Up commands and menus as Ammonite folder windows. DING is not disabled for you; after
installing, log out and back in, then switch:</p>
<pre>sudo apt install ammonite-desktop
gnome-extensions disable ding@rastersoft.com &amp;&amp; gnome-extensions enable ammonite-desktop@webaugur.com
# back to DING:
gnome-extensions disable ammonite-desktop@webaugur.com &amp;&amp; gnome-extensions enable ding@rastersoft.com</pre>
<h2>Optional: keep Recent Files clean</h2>
<p><code>ammonite-recent-nanny</code> keeps <code>~/.local/share/recently-used.xbel</code> (the Recent Files list used by
GTK Open/Save dialogs) clean and trimmed: it drops entries for missing local files, files on removable or network
mounts that are not mounted, non-<code>file://</code> URIs, entries older than 30 days, and all but the 100 newest.
A systemd user timer (hourly) and path unit (when the list changes) run it; it rewrites the list only when
something changed. Preview first with <code>ammonite-recent-nanny --dry-run --verbose</code>.</p>
<pre>sudo apt install ammonite-recent-nanny</pre>
<h2>Packages</h2>
<ul>
$(for d in pool/main/a/*/*.deb; do echo "<li><a href=\"$d\">$(basename "$d")</a></li>"; done)
</ul>
<h2>Signing key</h2>
<p>Fingerprint: <code>$FPR</code><br>
<a href="ammonite-archive-keyring.gpg">ammonite-archive-keyring.gpg</a> &middot;
<a href="ammonite-archive-keyring.asc">ammonite-archive-keyring.asc</a></p>
</body>
</html>
EOF
touch .nojekyll

gpg --batch --verify "dists/$SUITE/InRelease" 2>&1 | grep -E 'Good signature|Primary key' || { echo "local signature check failed" >&2; exit 1; }

git add -A
if git diff --cached --quiet; then
  echo "gh-pages already up to date"
else
  git commit -q -m "APT repo: publish $(for d in "${DEBS[@]}"; do basename "$d"; done | paste -sd' ' -)"
fi
git log --oneline -1
if [ "$PUSH" = 1 ]; then
  git push origin gh-pages
fi
echo "Worktree: $WT"
