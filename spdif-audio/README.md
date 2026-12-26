# ammonite-spdif-audio

Optical (TOSLINK) and coaxial S/PDIF digital surround support for Ammonite OS
(webaugur/ammonite#57).

## What it installs

- `/usr/share/wireplumber/wireplumber.conf.d/50-ammonite-spdif.conf`
  WirePlumber 0.5 `monitor.alsa.rules` drop-in. On S/PDIF output nodes only
  (`node.name` matching `~alsa_output\\..*\\.iec958-.*`) it sets
  `iec958.codecs = [ PCM AC3 DTS ]`, so PipeWire accepts uncompressed stereo
  PCM plus Dolby Digital (AC-3) and DTS passthrough. mpv, VLC and Kodi can then
  bitstream 5.1 tracks once passthrough is enabled in the player. HDMI nodes
  keep their ELD-detected codecs; analog and Bluetooth nodes are not matched.
- `/usr/bin/ammonite-spdif-probe`
  Read-only report of ALSA cards, HDMI ELD codec capabilities, onboard HDA
  S/PDIF pins, and PipeWire IEC958/HDMI sinks, profiles and passthrough codecs.
  Optical/coaxial S/PDIF is unidirectional, so the receiver cannot report its
  codecs. `ammonite-spdif-probe pick` is an interactive picker with short test
  bursts:
  - stereo PCM channel identification (Front Left, Front Right)
  - Dolby Digital 5.1 AC-3 passthrough burst (IEC 61937)
  - DTS 5.1 passthrough burst (IEC 61937)
  - live 5.1 -> AC-3 encoding through the `Digital Surround 5.1 (IEC958/AC3)`
    profile (ALSA `a52` from libasound2-plugins)

  It then applies the chosen setting: `passthrough` (stereo PCM profile with
  PCM/AC3/DTS passthrough), `live-ac3` (real-time AC-3 encoding of desktop and
  game surround), or `stereo` (PCM only). Non-interactive equivalents:
  `ammonite-spdif-probe test pcm|ac3|dts|ac3-live [--device CARD]` and
  `ammonite-spdif-probe apply passthrough|live-ac3|stereo [--device CARD]`.
  `test ... --dry-run DIR` only writes the burst WAV files.

## Notes

- The ALSA `a52` encoder is already enabled by Ubuntu's libasound2-plugins
  (`/etc/alsa/conf.d/60-a52-encoder.conf`), and ACP `default.conf` already
  defines the `iec958-ac3-surround-51` profile, so no ALSA configuration is
  shipped.
- Compressed passthrough is bit-exact only at 100% sink volume.
- WirePlumber restores saved route codecs. If a S/PDIF route was already saved
  before this package was installed, run `ammonite-spdif-probe apply passthrough`
  once, or use the picker.
- The WirePlumber drop-in is read when WirePlumber starts (log out and back in).

## Live DTS encoding (ammonite-dcaenc, since 0.2.0-1)

`ammonite-dcaenc` packages upstream dcaenc 3 (Alexander E. Patrakov,
LGPL-2.1+, https://gitlab.com/patrakov/dcaenc, commit
9b89d76025bfdaffd2ed59f51225316c1da8c5ce, tag v3). It installs the ALSA plugin
`libasound_module_pcm_dca.so` and the `dca` / `dcahdmi` PCM definitions
(`/usr/share/alsa/alsa.conf.d/60-dca-encoder.conf`, linked from
`/etc/alsa/conf.d/`), so PipeWire offers "Digital Surround 5.1 (IEC958/DTS)"
and "Digital Surround 5.1 (HDMI/DTS)". `ammonite-spdif-probe` adds
`test dts-live`, `apply live-dts`, and picker entries for both.

dcaenc sends raw DTS frames by default. Some receivers need IEC 61937-5
wrapping and others reject it; to enable wrapping add
`defaults.pcm.dca.iec61937 1` to /etc/asound.conf.
