# ammonite-lang-chr

Cherokee (chr / ᏣᎳᎩ) UI translations for the Ammonite / Ubuntu 26.04 GNOME 50
desktop, packaged as ammonite-lang-chr_0.1.0-1_all.deb.

- Catalogs install to /usr/share/locale-langpack/chr/LC_MESSAGES/ (Ubuntu's
  language-pack location, which glibc searches). /usr/share/locale/chr/ is
  owned by iso-codes (iso_3166-1) and is left untouched.
- Domains: gnome-shell, gnome-shell-extensions, gnome-control-center-2.0,
  nautilus, gtk40, gtk30, iso_639-2, iso_639-3.
- "World"/"Earth" is translated as ᎡᎶᎯ (Elohi), e.g. "World Clocks" → ᎡᎶᎯ ᎠᏟᎢᎵᏙᎯ.
- Depends on the English, German and French language packs (Canadian French uses
  the French pack with the fr_CA.UTF-8 locale), locales and ammonite-fonts-noto.
- debian/postinst generates en_US.UTF-8, fr_CA.UTF-8, de_DE.UTF-8, chr_US.UTF-8.

Regenerate catalogs: python3 gen-po.py <dir with msgunfmt'd de catalogs>
Build: ./build-deb.sh (output in dist/).
