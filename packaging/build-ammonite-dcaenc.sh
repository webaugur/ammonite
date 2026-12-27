#!/usr/bin/env bash
# Build ammonite-dcaenc (Architecture: amd64): upstream dcaenc 3 (Alexander E.
# Patrakov, LGPL-2.1+), the real-time DTS Coherent Acoustics encoder, with its
# ALSA plugin libasound_module_pcm_dca.so. PipeWire's alsa-card-profile already
# defines "Digital Surround 5.1 (IEC958/DTS)" (dca:%f) and
# "Digital Surround 5.1 (HDMI/DTS)" (dcahdmi:%f); they appear once this plugin
# and its PCM definitions are installed (webaugur/ammonite#57).
#
# Upstream source: spdif-audio/dcaenc (gitlab.com/patrakov/dcaenc commit
# 9b89d76025bfdaffd2ed59f51225316c1da8c5ce, tag v3), unmodified.
#
# Ships:
#   /usr/bin/dcaenc
#   /usr/lib/x86_64-linux-gnu/libdcaenc.so.0(.0.0)
#   /usr/lib/x86_64-linux-gnu/alsa-lib/libasound_module_pcm_dca.so
#   /usr/share/alsa/alsa.conf.d/60-dca-encoder.conf   (dca and dcahdmi PCMs)
#   /etc/alsa/conf.d/60-dca-encoder.conf -> the file above (same mechanism as
#       libasound2-plugins' 60-a52-encoder.conf)
# Upstream also installs headers, libdcaenc.so, dcaenc.pc and puts dca.conf in
# /usr/share/alsa/pcm, which alsa-lib does not read automatically; those are
# left out.
#
# Usage: packaging/build-ammonite-dcaenc.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$REPO/spdif-audio/dcaenc"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-dcaenc
DEBVER="${AMMONITE_DEBVER:-3-2}"
WORK="${TMPDIR:-/tmp}/$PKG-build"
ROOT="${TMPDIR:-/tmp}/$PKG-root"
LIBDIR=/usr/lib/x86_64-linux-gnu

rm -rf "$WORK" "$ROOT"
mkdir -p "$WORK"
cp -a "$SRC/." "$WORK/"
cd "$WORK"
autoreconf -f -i >/dev/null 2>&1
./configure --prefix=/usr --libdir="$LIBDIR" >/dev/null
make -j2 >/dev/null

mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/bin" "$ROOT$LIBDIR/alsa-lib" \
  "$ROOT/usr/share/alsa/alsa.conf.d" "$ROOT/etc/alsa/conf.d" "$ROOT/usr/share/doc/$PKG"
chmod 755 "$ROOT" "$ROOT/DEBIAN"
install -m 755 .libs/dcaenc "$ROOT/usr/bin/dcaenc"
install -m 644 .libs/libdcaenc.so.0.0.0 "$ROOT$LIBDIR/libdcaenc.so.0.0.0"
ln -s libdcaenc.so.0.0.0 "$ROOT$LIBDIR/libdcaenc.so.0"
install -m 644 .libs/libasound_module_pcm_dca.so "$ROOT$LIBDIR/alsa-lib/libasound_module_pcm_dca.so"
strip --strip-unneeded "$ROOT/usr/bin/dcaenc" "$ROOT$LIBDIR/libdcaenc.so.0.0.0" \
  "$ROOT$LIBDIR/alsa-lib/libasound_module_pcm_dca.so"
install -m 644 dca.conf "$ROOT/usr/share/alsa/alsa.conf.d/60-dca-encoder.conf"
ln -s /usr/share/alsa/alsa.conf.d/60-dca-encoder.conf "$ROOT/etc/alsa/conf.d/60-dca-encoder.conf"

install -m 644 COPYING "$ROOT/usr/share/doc/$PKG/copyright"
cat >> "$ROOT/usr/share/doc/$PKG/copyright" <<'EOC'

----
Package: ammonite-dcaenc
Upstream: dcaenc 3, https://gitlab.com/patrakov/dcaenc
Upstream commit: 9b89d76025bfdaffd2ed59f51225316c1da8c5ce (tag v3, 2022-01-03)
Author: Alexander E. Patrakov <patrakov@gmail.com>
License: LGPL-2.1-or-later (see the license text above)
Packaged for Ammonite OS, unmodified upstream source, webaugur/ammonite#57.
EOC
install -m 644 README "$ROOT/usr/share/doc/$PKG/README.upstream"
cat > "$ROOT/usr/share/doc/$PKG/changelog.Debian" <<EOC
$PKG ($DEBVER) stable; urgency=medium

  * alsaplugin.c: destroy any prior dcaenc context and reset bufpos = 0 in
    dcaplug_init() so ALSA XRUN (snd_pcm_mmap_commit Broken pipe) recovery
    does not leak encoder contexts or misalign 512-frame DTS blocks
    (webaugur/ammonite#72).

 -- David L Norris <dave@webaugur.com>  $(date -R)

$PKG (3-1) stable; urgency=medium

  * Package upstream dcaenc 3 (commit 9b89d76) for Ammonite OS so PipeWire
    offers live DTS 5.1 encoding on S/PDIF (dca:%f) and HDMI (dcahdmi:%f)
    outputs (webaugur/ammonite#57). The ALSA plugin goes to the multiarch
    plugin directory used by libasound2-plugins, and dca.conf is installed as
    /usr/share/alsa/alsa.conf.d/60-dca-encoder.conf with the matching
    /etc/alsa/conf.d symlink so the dca and dcahdmi PCMs are defined.

 -- David L Norris <dave@webaugur.com>  $(date -R)
EOC
gzip -9n -f "$ROOT/usr/share/doc/$PKG/changelog.Debian"

cat > "$ROOT/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
if [ "$1" = "configure" ] && command -v ldconfig >/dev/null 2>&1; then
  ldconfig
fi
exit 0
EOS
cat > "$ROOT/DEBIAN/postrm" <<'EOS'
#!/bin/sh
set -e
if command -v ldconfig >/dev/null 2>&1; then
  ldconfig
fi
exit 0
EOS
chmod 755 "$ROOT/DEBIAN/postinst" "$ROOT/DEBIAN/postrm"
sh -n "$ROOT/DEBIAN/postinst"; sh -n "$ROOT/DEBIAN/postrm"

find "$ROOT/usr" "$ROOT/etc" -type d -exec chmod 755 {} +
( cd "$ROOT" && find usr etc -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum > DEBIAN/md5sums )

# Shared-library dependencies from the ELF NEEDED entries (dpkg-shlibdeps needs
# a debian/control tree, so map the libraries to their packages directly).
SHLIBS="$(for f in "$ROOT/usr/bin/dcaenc" "$ROOT$LIBDIR/libdcaenc.so.0.0.0"     "$ROOT$LIBDIR/alsa-lib/libasound_module_pcm_dca.so"; do
  ldd "$f" | awk '{print $3}' | grep '^/' || true
done | sort -u | while read -r l; do dpkg -S "$(readlink -f "$l")" 2>/dev/null | cut -d: -f1; done   | grep -v '^ammonite-dcaenc$' | sort -u | paste -sd, - | sed 's/,/, /g')"
[ -n "$SHLIBS" ] || SHLIBS="libc6, libasound2t64 (>= 1.0.16)"

SIZE="$(du -ks "$ROOT/usr" | awk '{print $1}')"
cat > "$ROOT/DEBIAN/control" <<EOC
Package: $PKG
Version: $DEBVER
Architecture: amd64
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: $SHLIBS
Section: sound
Priority: optional
Homepage: https://gitlab.com/patrakov/dcaenc
Description: Real-time DTS 5.1 encoder and ALSA plugin (dcaenc) for Ammonite OS
 dcaenc encodes multichannel PCM to DTS Coherent Acoustics in real time.
 Its ALSA plugin provides the dca and dcahdmi PCMs, which PipeWire's
 alsa-card-profile uses for the "Digital Surround 5.1 (IEC958/DTS)" and
 "Digital Surround 5.1 (HDMI/DTS)" output profiles, so desktop apps and
 games can send live 5.1 to a DTS-capable receiver over optical or coaxial
 S/PDIF.
EOC

mkdir -p "$OUT"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$OUT/${PKG}_${DEBVER}_amd64.deb" >/dev/null
echo "$OUT/${PKG}_${DEBVER}_amd64.deb"
