#!/usr/bin/env bash
# Build ammonite-spdif-audio (Architecture: all): optical/coaxial S/PDIF digital
# surround support. Ships a WirePlumber 0.5 drop-in that allows PCM/AC-3/DTS
# passthrough on S/PDIF sinks and the ammonite-spdif-probe report/picker tool
# with test bursts (webaugur/ammonite#57).
#
# Ships:
#   /usr/bin/ammonite-spdif-probe
#   /usr/share/wireplumber/wireplumber.conf.d/50-ammonite-spdif.conf
# No maintainer scripts: nothing is restarted and no user settings are touched.
#
# Usage: packaging/build-ammonite-spdif-audio.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/spdif-audio"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-spdif-audio
DEBVER="${AMMONITE_DEBVER:-0.3.1-1}"
ROOT="${TMPDIR:-/tmp}/$PKG-root"

python3 -m py_compile "$SRC/ammonite-spdif-probe" "$SRC/ammonite-spdif-mixer-guard"
rm -rf "$SRC/__pycache__"
spa-json-dump "$SRC/50-ammonite-spdif.conf" >/dev/null

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/bin" \
  "$ROOT/usr/lib/systemd/user/wireplumber.service.wants" \
  "$ROOT/usr/share/wireplumber/wireplumber.conf.d" "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"
install -m 755 "$SRC/ammonite-spdif-probe" "$ROOT/usr/bin/ammonite-spdif-probe"
install -m 755 "$SRC/ammonite-spdif-mixer-guard" "$ROOT/usr/bin/ammonite-spdif-mixer-guard"
install -m 644 "$SRC/ammonite-spdif-mixer-guard.service" "$ROOT/usr/lib/systemd/user/ammonite-spdif-mixer-guard.service"
ln -s ../ammonite-spdif-mixer-guard.service "$ROOT/usr/lib/systemd/user/wireplumber.service.wants/ammonite-spdif-mixer-guard.service"
install -m 644 "$SRC/50-ammonite-spdif.conf" "$ROOT/usr/share/wireplumber/wireplumber.conf.d/50-ammonite-spdif.conf"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"
cp "$REPO/LICENSE" "$ROOT/usr/share/doc/$PKG/copyright"

cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * ammonite-spdif-mixer-guard no longer watches pw-dump --monitor and re-runs a
    full pw-dump on every PipeWire event. Its own pw-dump clients showed up in
    that monitor stream, so it woke itself about twice a second and used about
    6.5% CPU at idle. It now sleeps until an ALSA mixer event on a USB sound
    card (libasound subscription), a sound card appearing or disappearing in
    /dev/snd (inotify), or a WirePlumber profile/route state save (inotify),
    then debounces for 1 s and checks the active USB iec958 sinks once, plus a
    60 s safety re-check. Same behavior, near-zero idle CPU
    (webaugur/ammonite#78).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG ($DEBVER) stable; urgency=medium

  * Ship ammonite-spdif-mixer-guard and user unit wanted by wireplumber.service
    so USB S/PDIF adapters without an IEC958 mixer control keep their hardware
    Speaker playback switch unmuted at 100% (0 dB) across login, replug, and
    profile switches without affecting analog profiles (webaugur/ammonite#70).
  * ammonite-spdif-probe apply now coordinates with ammonite-sound-nanny
    GSettings, verifies that the requested profile and sink actually stuck
    (exiting nonzero if reverted or missing), persists iec958Codecs on the
    WirePlumber Device Route as well as the Node, and runs mixer-guard.
  * 50-ammonite-spdif.conf adds 1024-frame ALSA headroom/period sizing for
    live DTS/AC-3 S/PDIF nodes to prevent USB XRUNs (webaugur/ammonite#72).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (0.2.0-1) stable; urgency=medium

  * Depend on ammonite-dcaenc (>= 3-1) for live DTS 5.1 encoding, so the
    Digital Surround 5.1 (IEC958/DTS) and (HDMI/DTS) profiles appear.
    ammonite-spdif-probe reports the dcaenc plugin and dca/dcahdmi PCMs, and
    adds the dts-live test burst and the live-dts apply mode, both in the
    interactive picker (webaugur/ammonite#57).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG ($DEBVER) stable; urgency=medium

  * Initial release: optical/coaxial S/PDIF digital surround support
    (webaugur/ammonite#57). WirePlumber drop-in enables PCM, AC-3 and DTS
    passthrough on S/PDIF sinks only; ammonite-spdif-probe reports HDMI ELD
    codecs and S/PDIF sinks/profiles and offers an interactive picker with
    stereo PCM, AC-3 and DTS passthrough and live 5.1 AC-3 test bursts.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

find "$ROOT/usr" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

SIZE="$(du -ks "$ROOT/usr" | awk '{print $1}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: ammonite-dcaenc (>= 3-2), alsa-utils, libasound2-plugins, wireplumber (>= 0.5), pipewire-bin, pipewire-pulse, pulseaudio-utils, ffmpeg, python3
Section: sound
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: Optical/coaxial S/PDIF digital surround support for Ammonite OS
 Lets S/PDIF outputs (USB optical TOSLINK or coaxial dongles) carry
 uncompressed stereo PCM and Dolby Digital (AC-3) / DTS 5.1 passthrough, so
 mpv, VLC and Kodi can bitstream surround tracks, and offers the live
 Digital Surround 5.1 (IEC958/AC3) profile that encodes desktop and game
 surround to Dolby Digital in real time.
 .
 ammonite-spdif-probe reports HDMI ELD codecs and S/PDIF sinks and profiles,
 and its interactive picker plays short test bursts (stereo PCM, AC-3 and
 DTS passthrough, live 5.1 AC-3) so the receiver's supported codecs can be
 checked by ear, then applies the chosen profile and passthrough codecs.
EOC

mkdir -p "$OUT"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$OUT/${PKG}_${DEBVER}_all.deb" >/dev/null
echo "$OUT/${PKG}_${DEBVER}_all.deb"
