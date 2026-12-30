# ammonite-midi

An optional Ammonite package that turns a desktop into a music and lighting workstation. Installing it pulls in a ready-to-use set of MIDI sequencing, software synthesis and DMX lighting tools that work on Wayland with PipeWire, with no X11 and no separate JACK server.

## What is MIDI?

MIDI (Musical Instrument Digital Interface) is a 1983 standard for instruments and computers to talk to each other. It carries no sound. It carries performance instructions such as "note C4 on, this hard", "note off", "pedal down" and "switch to patch 12". A keyboard, sequencer or computer sends those messages, and a synthesizer, hardware or software, turns them into audio. Because it's just instructions, a whole song fits in a few kilobytes and can be edited note by note.

## What is DMX?

DMX512 is the standard for controlling stage and architectural lighting. A controller sends a repeating stream of 512 channel values (0 to 255) down a single cable, and each light listens on its own channels for things like brightness, color, position and strobe. Modern setups often carry DMX over Ethernet using Art-Net or sACN. Like MIDI, it is control data, not power or video.

## What's included

- **Rosegarden**: MIDI sequencer and music notation editor.
- **Qtractor**: lighter MIDI and audio sequencer (recommended).
- **Qsynth / FluidSynth + General MIDI soundfont**: a software synthesizer, so MIDI makes sound through your speakers.
- **DSSI synth plugins**: extra instruments Rosegarden can play directly.
- **drumstick-tools**: a MIDI file player and utilities for ALSA MIDI ports.
- **VMPK**: an on-screen piano keyboard (recommended).
- **QLC+**: a DMX lighting console with fixtures, scenes, chasers, a show timeline and MIDI control.
- **OLA (Open Lighting Architecture)**: the daemon that talks to USB DMX interfaces, Art-Net and sACN.
- **PipeWire JACK support**: lets JACK-based apps like Rosegarden use the normal PipeWire audio system.
- **Qt Wayland**: native Wayland support for these Qt apps.
- **midisport-firmware**: firmware loader for M-Audio MidiSport USB interfaces (recommended).

## Quick start

1. Open Qsynth and start it, so there's a synth to hear.
2. Open Rosegarden. In Studio > Manage MIDI Devices, point the output at "Qsynth" (or at a hardware MIDI port).
3. For lighting, open QLC+ and choose an output in its Inputs/Outputs tab: OLA for USB DMX dongles, or Art-Net/E1.31 directly.

Install with `sudo apt install ammonite-midi`.
