#!/usr/bin/env bash
# Build the optional ammonite-midi .deb (Architecture: all): a metapackage for
# MIDI sequencing and playback, plus DMX lighting control, on Ammonite.
# It is NOT a dependency of ammonite-desktop; install it on demand:
#   sudo apt install ammonite-midi
# JACK applications use PipeWire through pipewire-jack. The PipeWire JACK
# library lives in /usr/lib/<triplet>/pipewire-0.3/jack/ and is only found
# ahead of libjack-jackd2-0 when the ld.so.conf.d drop-in is installed, so this
# package ships that drop-in as a conffile and triggers ldconfig.
# jackd2 (the separate JACK server) is deliberately not depended on.
# Usage: packaging/build-midi-deb.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-midi
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
ROOT="${TMPDIR:-/tmp}/ammonite-midi-root"
LDCONF=etc/ld.so.conf.d/pipewire-jack-x86_64-linux-gnu.conf

rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/etc/ld.so.conf.d" "$ROOT/usr/share/doc/$PKG"

cat > "$ROOT/$LDCONF" <<'EOF'
/usr/lib/x86_64-linux-gnu/pipewire-0.3/jack/
EOF
chmod 644 "$ROOT/$LDCONF"
echo "/$LDCONF" > "$ROOT/DEBIAN/conffiles"
# ldconfig must rerun after install and removal so the library search path changes.
echo "activate-noawait ldconfig" > "$ROOT/DEBIAN/triggers"

cat > "$ROOT/usr/share/doc/$PKG/copyright" <<'EOF'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: ammonite-midi

Files: *
Copyright: 2026 David L Norris <dave@webaugur.com>
License: GPL-3+
EOF

cat > "$ROOT/usr/share/doc/$PKG/README" <<'EOF'
ammonite-midi
=============
Optional MIDI and DMX lighting bundle for Ammonite. Install with:
  sudo apt install ammonite-midi

JACK programs (Rosegarden, Qsynth and others) talk to PipeWire through the
PipeWire JACK library. This package adds
/etc/ld.so.conf.d/pipewire-jack-x86_64-linux-gnu.conf so that library is used
instead of the JACK library from libjack-jackd2-0. No separate JACK server is
installed. To run one program against PipeWire without the drop-in, use
"pw-jack <program>".
EOF

SIZE=$(du -sk "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END {print s}')
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: all
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: rosegarden, qt6-wayland, qtwayland5, drumstick-tools, qsynth, fluidsynth, fluid-soundfont-gm, whysynth, hexter, fluidsynth-dssi, pipewire-jack, qlcplus, ola
Recommends: dssi-host-jack, dssi-utils, calf-plugins, vmpk, midisport-firmware, qtractor
Section: sound
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: MIDI sequencing, playback and DMX lighting control for Ammonite
 Optional bundle for making music with MIDI and controlling stage lighting.
 Installs Rosegarden, a MIDI and audio sequencer with notation and piano-roll
 editing, and drumstick-player (drumstick-tools) for simple playback of MIDI
 files. Qsynth and FluidSynth play General MIDI sounds through the speakers
 using the fluid-soundfont-gm sound bank. The DSSI synth plugins WhySynth,
 Hexter and FluidSynth-DSSI give Rosegarden instruments to play, which it
 needs because it makes no sound by itself.
 .
 Qt programs run natively on Wayland through qt6-wayland and qtwayland5.
 JACK programs use PipeWire through pipewire-jack; this package installs the
 library search path so they find PipeWire's JACK library, and no separate
 JACK server is installed.
 .
 For lighting, QLC+ controls DMX lighting fixtures, and OLA (the Open
 Lighting Architecture) is the DMX engine behind it.
 .
 Recommended extras: the DSSI host and utilities, Calf plugins, the VMPK
 virtual MIDI keyboard, firmware for M-Audio MidiSport USB MIDI interfaces,
 and the Qtractor sequencer.
EOF

mkdir -p "$OUT"
DEB="$OUT/${PKG}_${DEBVER}_all.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"
