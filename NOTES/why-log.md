# Ammonite why-log

Newest first. Machine: Tower5810, repo: /home/user/Documents/Grok_Automation/Ammonite

## 2026-12-11 - Phase 0: clone, deps, baseline build (Pictor)
- **What:** Cloned GNOME/nautilus branch gnome-50 (single-branch) into this folder; local working branch `ammonite-main` off `gnome-50`. `gnome-50` stays a clean upstream-tracking branch.
- **Why:** David named the fork "Ammonite" (a previous, spiral-shelled form) to restore GNOME 2 spatial file-manager behaviour on GNOME 50 / GTK4.
- **Upstream pin:** gnome-50 @ 6df0e9892c270210d8c46c13bcb1e0e2b509177b ("Post-release version bump", 2026-11-23, 50.5 + 1 commit). meson project version 50.6.
- **Upstream policy (David, 2026-12-11):** pull bugfixes FROM GNOME only; nothing is ever pushed back. Remote `upstream` = GNOME GitLab, push URL set to DISABLED. `origin` = github.com/webaugur/ammonite.
- **Deps:** deb-src is not enabled on Tower5810, so `apt-get build-dep` was not used and apt sources were not touched. Installed the exact -dev packages meson asked for instead (list in phase-map.md).
- **gexiv2:** gnome-50 wants gexiv2-0.16; Ubuntu 26.04 only ships 0.14. It is only needed by the image-properties extension, so the baseline is built with `-Dextensions=false` (audio-video-properties and image-properties pages off). Revisit if we want them back.
- **Build config:** `meson setup _build --prefix=/home/user/.local/opt/ammonite -Dtests=none -Dextensions=false -Ddocs=false`; `nice -n19 ionice -c3 ninja -C _build -j8`. `_build/` is in .git/info/exclude. Nothing installed system-wide; /usr/bin/nautilus untouched.
- **Gotcha:** `_build/src/nautilus --version` while stock Nautilus is running printed the STOCK instance's "50.0": same app ID org.gnome.Nautilus, so the command line is forwarded over D-Bus to the primary instance (--version is handled in nautilus_application_command_line, src/nautilus-application.c:752). Ammonite needs its own app ID before any side-by-side testing (Phase 1 step 0). With stock Nautilus not running the build reports 50.6.
- **Search stretch goal (David, t59u):** later, remove Nautilus's built-in search and hook up what GNOME Search uses. Mapped only, no code. See phase-map.md "Search stretch goal".
