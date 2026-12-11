# Ammonite classic pattern pack

Optional tiled folder-background textures for Ammonite's **Folder Background**
dialog (Edit > Folder Background..., or Properties > Background on a folder).

## Contents

28 classic GNOME 2 Nautilus tiled background patterns, taken unmodified from the
`usr/share/caja/patterns/` directory of Ubuntu's `caja-common` package
(1.26.4-2, Ubuntu 26.04 "resolute"). Caja is the MATE desktop's fork of
GNOME 2 Nautilus and still ships the original Nautilus pattern set.

Left out on purpose:

- `reset.png`: the "no pattern / reset" arrow chip from the old Backgrounds and
  Emblems dialog, not a texture (Ammonite has its own Reset to Default).
- `gnome.jpg`, `dark-gnome.jpg`: GNOME footprint logo tiles (branding).

## Provenance and license

`caja-common`'s `usr/share/doc/caja-common/copyright` lists
`data/patterns/*.png` and `data/patterns/*.jpg` as "No copyright" claimed,
licensed **GPL-2+**. The patterns come from GNOME 2 Nautilus (Eazel-era
artwork), which was GPL. GPL-2+ is compatible with Ammonite's GPL-3.0-or-later.

## Install location

Built and installed by default (`meson configure -Dpattern-pack=false` to
leave it out) into `<prefix>/share/ammonite/patterns/`. Ammonite also reads
`~/.local/share/ammonite/patterns/` for patterns you add yourself (a file with
the same name there replaces the bundled one). If neither folder has any
pattern images, the dialog simply hides the Patterns section.
