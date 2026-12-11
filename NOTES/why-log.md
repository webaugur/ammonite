# Ammonite why-log

Newest first. Machine: Tower5810, repo: /home/user/Documents/Grok_Automation/Ammonite

## 2026-12-11 - Phase 1A / commit 1: side-by-side identity (Pictor)
- **What:** app ID `com.webaugur.Ammonite` (meson.build `application_id`); binary `ammonite` (src/meson.build); GSettings schemas renamed `org.gnome.nautilus.*` -> `com.webaugur.ammonite.*` with paths `/com/webaugur/ammonite/...` (data/com.webaugur.ammonite.gschema.xml, enum ids too); D-Bus object paths `/com/webaugur/Ammonite[PROFILE]/{FileOperations2,SearchProvider}`; data files renamed with git mv to `com.webaugur.Ammonite.*` (desktop, service, search-provider ini, metainfo). Desktop entry/metainfo/--version now say Ammonite.
- **Decisions:**
  - Phase map said `org.webaugur.Ammonite`; David's brief says `com.webaugur.Ammonite`, which is what is used.
  - Kept the gresource prefix `/org/gnome/nautilus` and all `nautilus-*.c` file names: they are process-internal (no runtime collision) and keeping them keeps merges from upstream gnome-50 cheap. Kept D-Bus interface name `org.gnome.Nautilus.FileOperations2` (a protocol name, not an identity), and the org.gnome.NautilusPreviewer client names (we use the stock previewer service).
  - **Schemas without env vars:** the prefix is not in XDG_DATA_DIRS, so `nautilus-global-preferences.c` has `ammonite_settings_new()`: look in the default schema source, else load `$prefix/share/glib-2.0/schemas` (compile-time `NAUTILUS_PREFIX_DATADIR`). No wrapper script is needed; `~/.local/bin/ammonite` is a plain symlink to the real binary. For the `gsettings` CLI use `gsettings --schemadir ~/.local/opt/ammonite/share/glib-2.0/schemas ...`.
  - **FileManager1 / shell search:** `org.freedesktop.FileManager1.service` is no longer installed and the object only claims the bus name if env `AMMONITE_CLAIM_FILEMANAGER1` is set (otherwise g_bus_own_name with FLAGS_NONE would queue behind stock and take the name over when stock quits). The GNOME Shell search-provider .ini is generated but not installed, so Shell search keeps using stock Nautilus.
  - Desktop entry: dropped `MimeType=` (inode/directory + archives) and X-Purism so Ammonite never competes as a default handler until David chooses to replace stock.
- **Verified (Tower5810, live Wayland session, stock `/usr/bin/nautilus --gapplication-service` pid 47665 running):** incremental rebuild 135 steps ~9 s, install ok; `ammonite --version` (no dbus-run-session) -> `Ammonite 50.6 (based on GNOME nautilus 50.6)`; stock untouched. Schemas listed from the prefix.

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
