# Bringing GNOME 2 Spatial Nautilus Back to GNOME 50

### How I forked Nautilus 50 into Ammonite to get back one window per folder, the menubar, manual icon layout, folder backgrounds and emblems, without touching stock Files

*[Image: docs/screenshots/spatial-window.png — An Ammonite spatial window: classic menubar on top, Places sidebar, path bar, and status bar along the bottom.]*

## Why I built Ammonite

> No one ever stopped to turn the desktop into an actual desktop. Just a junk drawer filled with sharp tools and glue.

GNOME 2 Nautilus treated every folder as a place. Open a folder and it got its own window. That window remembered its size, its view and where you had scrolled. You could put the icons wherever you liked, give the folder a background color or a pattern, and stick an emblem on a file so you could spot it later. There was a real menu bar at the top and a status bar at the bottom that told you how many items were in the folder and how much disk space was left.

Over the years Nautilus moved to the browser model and then kept trimming. Now it only does browser windows and tabs. The menu bar became header-bar buttons. The status bar is gone. Icons sit in a sorted grid and nowhere else. Per-folder backgrounds went away. It still *reads* and draws emblems from `metadata::emblems`, but there's no UI left to set them.

I missed the old behavior, and complaining about it on forums doesn't bring it back. So I forked Nautilus 50 (branch `gnome-50`) and put it back, on current GTK4 and libadwaita. The fork is called **Ammonite**, and the package is `ammonite-shell`.

It doesn't replace anything. Stock `/usr/bin/nautilus` stays exactly where it is, and Ammonite runs next to it with its own identity. If you like modern Files, keep using it. If you want spatial folders, run `ammonite-shell`.

## What came back from GNOME 2

### Spatial windows

Spatial mode is on by default. Each folder gets one window. If you open a folder that's already open, Ammonite raises the existing window instead of making a second one. That goes for double-click and Enter, the Places sidebar, the path bar, **Go > Open Parent**, `ammonite-shell /path` and D-Bus opens.

**Shift+double-click** or **middle-click** on a folder opens it and closes the window you came from, the same as in GNOME 2.

Each local folder remembers its window size, icon or list view, zoom level and scroll position, and gets them back the next time you open it. These are stored in GVfs metadata, for example `ammonite-spatial-window-geometry`, which is the same mechanism GNOME 2 used.

I kept the modern parts that I actually use. Spatial windows still have the Places sidebar and its toggle (F9), plus the toolbar with back/forward and the path bar. The tab bar is hidden in spatial mode. If you want a browser window for one folder, **View > Open in Browser Window** does that without changing the global setting. **View > Spatial Mode** turns spatial mode on or off for every open window.

### The classic menubar

Every window has a real menu bar again: **File, Edit, View, Go, Places, Help**. The usual commands are where you'd expect them, and so are the Ammonite-specific ones: Folder Background, Arrange Items Manually, Keep Aligned, Clean Up by Name, Show Menu Bar, Show Status Bar, Spatial Mode. **View > Show Menu Bar** hides it if you don't want it.

*[Image: docs/screenshots/menubar-view-menu.png — The View menu, with the manual layout, bar and spatial mode toggles.]*

Ammonite also exports the same menu bar through GTK's `org.gtk.Menus` / `org.gtk.Actions` interfaces. With my companion GNOME Shell extension [`top-menubar@webaugur.com`](https://github.com/webaugur/gnome-top-menubar) enabled, the in-window menu bar hides and the menu shows up in the GNOME top panel. Turn the extension off and the in-window bar comes back.

### The bottom status bar

The status bar is back at the bottom. With nothing selected it shows the item count. With a selection it shows something like `"bravo.txt" selected (10 bytes)`. It also shows free space on the current filesystem, for example `Free space: 8.2 GB`. **View > Show Status Bar** toggles it. While it's shown, the floating selection overlay is hidden so you don't see the same text twice.

### Freeform icon positioning

**View > Arrange Items Manually** (also in the folder right-click menu) switches a folder from the sorted grid to a freeform canvas, where you can drag icons anywhere. **Keep Aligned** snaps dropped icons to the grid, **Clean Up** and **Clean Up Selection** snap icons to their nearest free grid cells in place, **Clean Up By** packs them by Name, Size, Type, or Date Modified (respecting folders-first), and **Reset Icon Positions** clears all saved coordinates back to the default grid. Rubber-band selection works from empty space, and Ctrl/Shift extend the selection. Emblems, thumbnails, folder backgrounds and zoom all draw on the canvas the same way they do in grid view.

*[Image: docs/screenshots/freeform-icon-canvas.png — Icons placed by hand on the freeform canvas, over the classic `blue_ridge` folder pattern.]*

Positions are saved per file in GVfs metadata (`ammonite-icon-position`). If a file still has an old GNOME 2 `nautilus-icon-position`, Ammonite reads it as a fallback but never writes it.

There are limits, and I'd rather list them than have you find them yourself. Manual layout works in Icon View in local folders with up to 500 items. Bigger folders, and search, recent, starred and trash views, fall back to the normal grid. You can't drag icons out of the canvas or onto a folder icon inside it while in manual mode. Positions aren't rescaled when you change the zoom, so use Clean Up by Name after zooming.

### Colors and Patterns for each folder

**Edit > Folder Background…**, or **Properties > Background** on a folder, opens the background dialog. You get six preset colors plus a custom color, a custom pattern (any image, tiled behind the files), and the classic GNOME 2 pattern pack: 28 tiled patterns as clickable swatches. The pack is installed by default. Patterns you drop into `~/.local/share/ammonite/patterns/` show up too. Label colors adjust to the background's brightness so the names stay readable, and changes apply right away. **Reset to Default** clears it.

*[Image: docs/screenshots/folder-background-dialog.png — The Folder Background dialog with color swatches and the 28 classic GNOME 2 patterns.]*

### Emblems

Properties now has an **Emblems** row for files and folders. It opens a page with a switch for each emblem and a **Clear All Emblems** button. The list is built from the active icon theme, meaning every `emblem-*` icon, so custom emblems you install are picked up automatically. An emblem that's already set on an item stays in the list even if your theme doesn't have it, so you can still turn it off. They're stored in GVfs `metadata::emblems`, the same key Nautilus already reads.

*[Image: docs/screenshots/emblems-picker-top.png — The Emblems page in Properties, with a switch for each emblem in the icon theme.]*

## What I added on top

### Side-by-side identity

Ammonite has its own application ID, `com.webaugur.Ammonite`, its own binary, `ammonite-shell`, its own GSettings schemas (`com.webaugur.ammonite.*`) and its own icon. It doesn't install the `org.freedesktop.FileManager1` service or the GNOME Shell search provider, so stock Nautilus keeps those jobs. The desktop entry doesn't declare a folder MIME type, so installing Ammonite doesn't make it your default file manager. You can choose it as the `inode/directory` handler if you want it to be.

### ZFS, only when it's there

My Documents and home directories are on ZFS, so I wanted the file manager to know about it. Ammonite's ZFS support is read-only and never required. It only shows up for a single local item on a `zfs` filesystem when the `zfs` command is in `PATH`. On anything else, like `/tmp`, nothing ZFS-related appears and no process is started.

- **ZFS Dataset page.** Properties gets a **ZFS** row that opens a page filled from an asynchronous `zfs get`. It shows the dataset name, mountpoint and scope, then compression and ratio, record size, atime, dedup, encryption and snapdir, then used, referenced, available, quota and refquota.
- **Instant dataset size.** Opening Properties on a dataset mountpoint like `~/Documents` normally walks the whole tree to add up the size and count items. On a big dataset that's slow. Ammonite skips that walk and shows the size straight from ZFS as `<logicalreferenced> (<referenced> on disk)`, for example `569G (477G on disk)`. A **Count Items** button runs the full count if you want it. Ordinary subfolders still get the normal count.

*[Image: docs/screenshots/zfs-instant-dataset-size.png — Properties on a ZFS dataset mountpoint: the size shows immediately, with a Count Items button for the full count.]*

- **Clickable snapshots.** The bottom of the ZFS Dataset page lists up to the 20 newest snapshots, each with its creation time and used size. Click one and that folder opens inside the snapshot in Ammonite, even when `snapdir` is hidden. On my machine, clicking `refactor-2026-10-25` opened `/home/.zfs/snapshot/refactor-2026-10-25/user`. Nothing is mounted or changed; it's read-only browsing.

*[Image: docs/screenshots/zfs-snapshots-list.png — The Snapshots section of the ZFS Dataset page. Clicking a snapshot opens that folder inside it.]*

### Seven upstream Nautilus 50 fixes

While auditing the fork base I found and fixed seven bugs in upstream Nautilus 50 code, tracked as [#1–#7](https://github.com/webaugur/ammonite/issues?q=is%3Aissue) on the Ammonite repo:

1. **#1:** A use-after-free in the Shell search provider's `GetResultMetas`. The request is now registered before `nautilus_file_list_call_when_ready()`, whose callback can run synchronously and free it.
2. **#2:** `GetResultMetas` could return a NULL meta. It now falls back from the requested ID to the canonical URI and then to a placeholder, so there's always one meta per ID.
3. **#3:** `ShowItemProperties` now returns early on an empty URI list, connects to the real `destroy` signal instead of `destroyed`, and holds the app only once a window exists.
4. **#4:** D-Bus Undo/Redo now holds the application until the undo or redo actually finishes (a new `undo-finished` signal), and `handle_move_uris2()` completes with `complete_move_uris`.
5. **#5:** Send by Email now uses weak references in its archive and portal callbacks, frees leaked `g_file_get_path()` results, and shows an error dialog if the temporary directory can't be created.
6. **#6:** Archive extraction skips the free-space check when the filesystem reports no free-space info or is ramfs, matching how copies already behaved.
7. **#7:** `nautilus_launch_application_by_uri` now frees its `GError` and shows a "Could not open with …" dialog on failure.

## Install it on Ubuntu

The `ammonite-shell` package is amd64 and installs side by side with stock Nautilus. It shares no file paths with Nautilus and has no `Replaces` or `Conflicts`. The repository is GPG-signed and hosted on GitHub Pages:

```sh
sudo install -d -m 0755 /etc/apt/keyrings
curl -fsSL https://webaugur.github.io/ammonite/ammonite-archive-keyring.gpg | sudo tee /etc/apt/keyrings/ammonite-archive-keyring.gpg >/dev/null
echo "deb [arch=amd64 signed-by=/etc/apt/keyrings/ammonite-archive-keyring.gpg] https://webaugur.github.io/ammonite stable main" | sudo tee /etc/apt/sources.list.d/ammonite.list
sudo apt update
sudo apt install ammonite-shell
```

Then run `ammonite-shell`, or start **Ammonite** from the app grid. The ZFS features are optional and use `zfsutils-linux`, which apt pulls in as a Recommends.

- Source: [github.com/webaugur/ammonite](https://github.com/webaugur/ammonite)
- Every feature, with settings keys and more screenshots: [FEATURES.md](https://github.com/webaugur/ammonite/blob/ammonite-main/FEATURES.md)

If there's a piece of GNOME 2 file management you miss that I haven't covered, tell me. I'd like to hear it.

## 2026-12-26 — Boot audio, desktop fade, hidden ZFSBootMenu and current initrds
- ammonite-splash 0.1.18-1 (05e4364): wait music now plays on each hardware PipeWire output, including outputs that appear late; previously it started on the default sink before hardware sinks appeared. Frame prefetch no longer runs at nice 10, and slightly late frames are displayed. 67 unit tests and 5 handoff tests passed (1 unit test ignored).
- ammonite-desktop 0.4.26-1 (5139f46c1): separate startup cover fades to the desktop over 550 ms, with a 4 second failsafe. Sandbox GNOME Shell showed the cover and removed it after 552 ms of fading.
- ammonite-zboot 0.1.2-1 and ammonite-initramfs 0.2.1-1 (5139f46c1): direct dracut bypassed initramfs post-update hooks, leaving ZFSBootMenu with an initrd from 2026-12-25. /boot is now watched and mirrored automatically, after APT transactions and at shutdown. Both boot menus are hidden by default; holding Space opens systemd-boot. The newest kernel with a matching initrd is the default.
- Published to the Ammonite APT repository (gh-pages dc03c0da5); pool grew from 109 to 113 packages, and all four downloads returned HTTP 200 with matching SHA-256.

## 2026-12-27 — On-demand Brave browser
- ammonite-brave 0.1.0-1 and ammonite-desktop 0.4.33-1 (58c522b12): because redistribution terms for Brave's official binary were ambiguous, Ammonite configures Brave's official signed APT repository and adds a desktop and dash launcher that installs Brave only when clicked. After installation, Brave becomes the system default browser without changing user MIME choices. Seven unit tests, an isolated signed APT update, isolated MIME checks, and a sandboxed launcher test passed; the simulated upgrade removed no packages.
- Published to the Ammonite APT repository (gh-pages 2ac18712f); pool grew from 131 to 133 packages, and all seven checked downloads returned HTTP 200 with matching SHA-256 and valid signatures.

## 2026-12-27 — Hot corners in fullscreen
- ammonite-shell 0.4.19-1 and ammonite-desktop 0.4.34-1 (6c792f687, #66): GNOME Shell ignored hot corners while a window was fullscreen. Ammonite now keeps them active by default, with a toggle in Ammonite Files Preferences > Mutter > Hot Corners. Isolated GNOME Shell 50.1 tests using a virtual pointer and a real fullscreen window passed, as did the settings UI binding checks.
- Published to the Ammonite APT repository (gh-pages 5ce4d9110); pool grew from 133 to 135 packages, and all seven checked downloads returned HTTP 200 with matching SHA-256 and valid signatures.

## 2026-12-27 — ammonite-ssh-config key management
- ammonite-ssh-config 0.1.0-1 (webaugur/ammonite-ssh-config 4cbd8d4) and ammonite-desktop 0.4.35-1 (fc6a67e0d, #68 milestone 1): Rust GTK4/libadwaita SSH Keys app to create, import, list, rotate, and remove keys and manage local authorized_keys. Rotated and removed keys are kept in ~/.ssh/ammonite-key-backups. Five integration tests passed, and an isolated GUI test created a key at 1366x768.

## 2026-12-27 — ammonite-ssh-config Hosts and key distribution
- ammonite-ssh-config 0.2.0-1 (webaugur/ammonite-ssh-config cebfa2a) and ammonite-desktop 0.4.36-1 (054786eed, #68): added a Hosts tab. Avahi automatically discovers SSH servers; Scan Network checks the local private LAN only when clicked; Add Host saves a host manually. Existing ~/.ssh/config hosts are shown read-only.
- OpenSSH did not advertise itself over Avahi, so the package installs /etc/avahi/services/ammonite-ssh.service. The manual scan is limited to physical private LAN interfaces, at most a /24 per interface, 32 workers, and 20 seconds, skipping ZeroTier and virtual bridges.
- Users can distribute an existing key or regenerate and redistribute one. Rotation retires the old key only after every selected host verifies the new key. Changed host keys require explicit acceptance of the new fingerprint.
- Default ssh-keyscan triggered OpenSSH PerSourcePenalties by opening several unauthenticated connections; host key retrieval now requests one key type at a time. Fixed removal of the previous remote key after rotation by using the activated key path.
- Eight integration tests passed (five key tests and three host tests), with remote operations tested against a throwaway local sshd. An isolated GUI test at 1366x768 showed saved, SSH config, and Avahi hosts.
- Published to the Ammonite APT repository (gh-pages ac6aafca8); pool grew from 137 to 139 packages, and all seven checked downloads returned HTTP 200 with matching SHA-256 and valid signatures.

## 2026-12-28 — Fix Hosts checkbox crash
- ammonite-ssh-config 0.2.1-1 (d20c036) and ammonite-desktop 0.4.37-1 (7e499fb0c): selecting a host crashed because the checkbox callback still held a mutable borrow of the selected hosts when updating the status label. The borrow is now released first. One regression unit test and eight integration tests passed; an isolated GUI test clicked multiple checkboxes and confirmed the status updates.
- Published to the Ammonite APT repository (gh-pages 072b46956); pool grew from 139 to 141 packages, with live HTTP, SHA-256, and GPG checks passing.

## 2026-12-28 — Wake sleeping SSH hosts and shared MAC addresses
- ammonite-ssh-config 0.3.0-1 (9ca9de8), ammonite-top-menubar 2.2-14 (3727338), and ammonite-desktop 0.4.38-1 (a48b978cd, #68): key distribution to Thumper failed because it was in deep sleep. SSH Keys now sends five Wake-on-LAN packets, retries, and waits up to 60 seconds for SSH. Both apps store MAC addresses as # ammonite-mac comments in ~/.ssh/config and migrate previously learned addresses from wake-hosts.json. A different live MAC is reported and is not saved without approval.
- 21 menubar tests and 13 SSH app tests passed. An isolated GUI test showed MAC addresses on host rows and the optional MAC field in Add Host.
- Published to the Ammonite APT repository (gh-pages e6bbbde5c); pool grew from 141 to 144 packages, with live HTTP, SHA-256, and GPG checks passing.

## 2026-12-29 — Installer: pick the right disk, check its health, optional SSD special vdev
- ammonite-installer 0.1.5-1 (c94f13da5, #75): Thumper had been installed onto a failing WD2003FYYS while its SSD sat blank. The installer now lists every disk with model, serial, size, transport, HDD/SSD and SMART health, and never picks a disk on an empty answer. A disk that fails SMART (overall FAILED, or reallocated, pending or uncorrectable sectors) triggers a warning and needs the serial typed, or --accept-unhealthy-disk for unattended installs.
- New optional special vdev: --special-vdev or an interactive prompt puts rpool metadata and blocks up to 32K on a second disk (special_small_blocks=32K), matching Tower5810, with a warning that it is not redundant.
- Tested with real installs inside a QEMU/KVM guest booted from the Live ISO: the special-vdev install completed and booted with the special vdev ONLINE; the default install kept the old layout and left the second disk blank.
- Published to the Ammonite APT repository (gh-pages 09aac0803); pool grew from 144 to 145 packages.

## 2026-12-29 — Live ISO: drop the duplicate kernel and initrd
- ammonite-live (ammonite-live#1): since the UEFI-only systemd-boot switch on 2026-12-26, the Live ISO stored the kernel and initrd twice, in ISO9660 casper/ and on the EFI partition systemd-boot loads from. The builders now leave the casper/ copies out, and respins read them from the EFI partition, falling back to casper/ for older ISOs. The ISO shrinks from 2,297,317,376 bytes to 2,010,269,696 bytes (about 2.01 GB), back under GitHub's 2 GiB release-asset limit.

## 2026-12-29 — Live image: raw .img disk image, ISO / CD boot dropped
- ammonite-live (ammonite-live#3): David chose to drop the ISO format ("They can install ubuntu if they want iso boot") after CD boot failed in systemd-boot (ammonite-live#2, closed as won't fix). The Live build now writes release/ammonite-live-26.04-amd64.img, a raw GPT disk image for USB sticks (dd, Etcher, GNOME Disks) and VMs attached as a disk. The UEFI El Torito CD boot record, boot catalog and the El Torito load-size patch are gone; the ISO9660 data partition labeled AMMONITE_2604 stays so the dracut root=live:CDLABEL= lookup and respins of older ISOs keep working.
- 2026-12-29: ammonite-recovery 0.1.4-1 (#76) removed its Dark/Light button and now follows GNOME's light/dark setting live through the desktop portal's SettingChanged signal, with a gsettings fallback.
- 2026-12-29: Live USB persistence restored (ammonite-live#4, ammonite#77): the .img gains a 16 MiB ext4 "persistence" partition that ammonite-live-config 0.2.0-1 grows to fill the stick on first boot; default, serial and safe-graphics boots save changes, a new fresh entry and Recovery boot clean. QEMU: grew to 14467 MiB on a 16 GiB stick, marker survived reboot over virtio and USB storage, verity still enforced.
- 2026-12-29: ammonite-sound-nanny 0.3.0-1 (ammonite-sound-nanny#1) fixed output switching on machines with two identical HDMI sound cards. Matching by description had picked the unplugged card and overridden manual choices 2164 times in 2.5 hours. It now uses stable card names, keeps selections made in GNOME's own menus, and no longer pushes cards onto digital profiles the user did not choose.
- 2026-12-29: ammonite-spdif-audio 0.3.1-1 (#78) cut the S/PDIF mixer guard from about 6.5% CPU at idle to near zero (0.00 s CPU in a 50 s idle window). The old guard re-ran a full pw-dump on every pw-dump --monitor message, and its own pw-dump clients appeared in that stream, so it woke itself about twice a second. It now sleeps until ALSA mixer events on USB cards, sound-card hotplug in /dev/snd, or WirePlumber profile-state saves, with a 60 s safety re-check.
- 2026-12-29: ammonite-sound-nanny 0.3.1-1 (ammonite-sound-nanny#2) packages ammonite-preferred-audio, the preferred-device-on-reconnect daemon that had been a loose ~/.local/bin script, and fixes its CPU loop. Like the S/PDIF mixer guard, it re-ran pw-dump on every pw-dump --monitor message, and its own pw-dump clients showed up in that stream, so it woke itself about twice a second: 11.62 s CPU in a 60 s idle window (about 19% of one core). It now parses the monitor stream and reacts only to node and default-device metadata changes, with a 60 s safety re-check: 0.40 s CPU in 60 s (0.67%) while the old daemon was still running beside it.

## 2026-12-29 — Lan Mouse: mouse and keyboard sharing across Linux machines
- David picked Lan Mouse over Deskflow for sharing one mouse and keyboard between machines, and asked that the desktop package require it. Ubuntu 26.04 has no lan-mouse package, so Ammonite now builds upstream Lan Mouse 0.12.0 itself (lan-mouse 0.12.0-1, webaugur/ammonite#79), with upstream's desktop entry, icon, systemd user unit and firewalld service file. ammonite-desktop 0.4.40-1 depends on lan-mouse (>= 0.12.0-1), so installed systems and the Live image get it. Verified: published debs return HTTP 200 with matching SHA-256, signatures good, apt candidate 0.4.40-1 pulls in lan-mouse 0.12.0-1.

## 2026-12-29 — Planned: doclog as Ammonite's search
- Design and epic only (webaugur/ammonite#92). doclog, the who/what/why file catalogue, is planned to replace localsearch for GNOME Shell search, the file browser and Open/Save dialogs, with pluggable sources such as Ammonite Link hosts and results in the ammonite-help search. The survey found that without localsearch the file browser's global search returns only recent files, so that gets a doclog backend before localsearch is switched off.

## 2026-12-29 — Ammonite Link: one app for all your machines
- What began as "can CopyQ share the clipboard over Lan Mouse?" became Ammonite Link (webaugur/ammonite#80), a single host-sharing app grown from the existing SSH key manager. The design covers Avahi discovery, pairing confirmed by pressing the other machine's power button, clipboard sync, encrypted PipeWire audio, optional screen sharing, showing the other machine as a workspace, and SSH tunneling. Pairing grants sharing only; shell access is a separate opt-in.
- First piece built, not yet released: a Wayland-native clipboard history. A GNOME Shell extension watches the clipboard through Mutter, with no X11 and no polling, and a Rust daemon keeps text and images in private files with pins, search and limits. 25 Rust tests and 23 checks in an isolated GNOME Shell 50 session passed.

## 2026-12-29 — doclog goes public and leaves its home machine
- doclog and ammonite-help now have public homes, github.com/webaugur/doclog and github.com/webaugur/ammonite-help, under GPL-3.0-or-later. ammonite-help's 0.1.2 fix, which had shipped without being committed, is recorded: GNOME Shell 50 moved a scrolling helper, so the HUD carries its own.
- doclog was written for one folder on one workstation. It now reads TOML config, catalogues the standard XDG user folders with a separate database for each, and merges them into one GNOME search index. An existing catalogue is detected and used in place with its old rules, ids and paths. 41 tests pass, including the original 19.
- Removing localsearch rides on packages Ammonite already had: ammonite-purge-nautilus stands in for Nautilus and ammonite-tracker-schemas supplies the settings schema the file browser still opens. In simulation that removes exactly three packages and keeps the desktop metapackage and portal. Search inside file contents is planned for later (webaugur/ammonite#103).

## 2026-12-29 — doclog learns to keep secrets and keep itself current
- Before doclog can index every desktop by default, it had to learn discretion. It skips SSH and GnuPG folders, password vaults, keyrings, browser profiles, .env and key files, strips credentials out of git remote URLs, and keeps its databases private to the user. It used to run git with safe.directory=*; now it reads commit details through an empty repository of its own, so a downloaded repo's config never gets a say. `doclog forget` erases an entry, its history and its search terms.
- Background indexing uses low-priority systemd user units. An inotify watcher updates just the folders that changed, and a periodic scan covers anything beyond its watch budget. The first scan waits for AC power. Idle, the watcher used no measurable CPU and never woke in 60 seconds.
- The original 565,396-entry catalogue is untouched by the new rules: on a copy, 20 of 20 queries returned exactly what doclog 1.0 did. 72 tests pass.

## 2026-12-29 — Pair two computers by pressing the power button
- Ammonite Link now finds other Ammonite machines on the LAN. To pair, both screens show the same six-digit code and you press the other machine's physical power button within 30 seconds. There is no on-screen Accept.
- Under GNOME a logind inhibitor alone doesn't stop the power button, because gsd-media-keys handles it. A small root helper grabs only the dedicated ACPI power-button devices for those 30 seconds; if it crashes, the kernel hands the button back.
- The code comes from a commit-then-reveal X25519 exchange. Machines without a power button fall back to a one-time PIN checked with SPAKE2. Rate limits keep strangers on the LAN from spamming prompts.
- Pairing grants sharing only. The SSH key it installs is restricted to Ammonite Link's own channel, and shell access is a separate opt-in. Clipboard sync is the first working feature.
- A freshly booted Live image is ready to pair, and headless machines generate their identity at first boot next to their SSH host keys. 52 unit and integration tests and 29 sandboxed checks pass.

- 2026-12-29 (Indiana, #82): Published ammonite-link 0.4.1-1 and transitional ammonite-ssh-config 0.4.1-1 (gh-pages cf8f21736, source e444ddd) with Lan Mouse input sharing; 55 cargo tests and 15 sandboxed Lan Mouse checks passed.

- 2026-12-29 (#105): The first real Tower to Thumper test bounced at the screen edge because GNOME gates remote input behind an on-screen prompt. Lan Mouse 0.12.0-2 now injects input through the kernel (uinput) via a small unprivileged broker, and Ammonite Link 0.4.2-1 assumes every machine is headless: it runs from boot and a press of the physical power button is the only confirmation. 58 unit tests and 23 sandboxed checks passed.

- 2026-12-29 (IND-142): New optional ammonite-midi package: Rosegarden, drumstick-player, Qsynth/FluidSynth with the GM soundfont, the WhySynth, Hexter and FluidSynth-DSSI plugins, Qt Wayland plugins, PipeWire's JACK library (with the ld.so drop-in, no jackd2 server), and QLC+ with OLA for DMX lighting. Recommended extras include VMPK, MidiSport firmware and Qtractor.

- 2026-12-29 (IND-143): New optional ammonite-llm package turns a machine into a local OpenAI-compatible LLM server: llama.cpp b13019 with Vulkan GPU acceleration, NUMA pinning, and a fetcher that copies the Qwen3-8B model over the LAN and verifies its checksum.

- 2027-01-01 (#80/#86/#114): Published ammonite-link 0.5.0-1 and transitional ammonite-ssh-config 0.5.0-1 (source a1c12a9, gh-pages b031c25ff). Added per-machine SSH user/host CAs in the root helper, LAN-pinned 5-minute bootstrap certs on power-button acceptance, VPN-friendly 24-hour user and host certs with automatic renewal and KRL revocation, optional per-host IP restriction (off by default), managed ~/.ssh/config and @cert-authority known_hosts, verified password-auth disable with ctl recovery, and non-blocking Wake-on-LAN with exponential backoff, Cancel button and desktop notifications. 61 workspace tests pass including a two-sshd non-root integration test.

- 2027-01-01 (#119): Published ammonite-link 0.5.1-1 and transitional ammonite-ssh-config 0.5.1-1 (source dedec5b, gh-pages 0b8d8ed84). Added diagnostic logging throughout incoming pairing, including drops, power-button helper results and notification failures, and normalized IPv4-mapped IPv6 addresses in LAN checks. 63 workspace tests passed in isolation; all 170 earlier debs kept.

## 2027-01-01 — Ammonite Link 0.5.2-1: pairing on machines with only a screen and a power button
- The daemon already sent CA, certificate and SSH principal operations to the root helper over SshCa1, but the helper's systemd unit used ProtectSystem=strict with no writable directories. The helper can now write to /etc/ammonite-link and /etc/ssh/sshd_config.d without a polkit dialog.
- If pairing fails after confirmation, both computers remove the partial pairing without revoking the user's persistent SSH key. A new test fails certificate signing on each side separately and then retries successfully.
- The GNOME extension attached to the daemon as soon as it claimed its bus name, before the daemon registered its objects, and then used the fallback notification. It now retries every 500 ms for up to 10 seconds.
- Before showing a prompt, the helper exclusively grabs every dedicated power-button device, including Thumper's event0 and event1, and logs failures. With multiple devices it keeps the grabs for 750 ms after release to absorb duplicate events. A failed grab refuses button confirmation.
- Every pairing request now reaches the desktop notification, /dev/console and text login terminals, wall and the journal, in both desktop and headless modes. PINs are kept out of wall and the journal.
- On the GDM login screen, the helper drops privileges to the greeter user and posts a critical notification on that session's bus. On a locked session, the extension displays the prompt in the screen shield. Decline and block are available from either computer.
- 69 workspace tests passed in isolation across the final runs. A sandboxed GNOME Shell test confirmed the critical notification during Do Not Disturb; a screenshot led to moving the persistent label so it no longer covers the notification.

## 2027-01-01 — Chain Link 0.5.3-1: wake and power down machines from the top panel
- Ammonite Link is now displayed as Chain Link; the package remains ammonite-link (webaugur/ammonite#120).
- A new Chain Link top-panel menu replaces the old Wake submenu while the extension is enabled. It lists configured and Avahi-discovered machines, paired or not, and combines entries only by Link identity or SSH host key. Wake uses the existing background Wake-on-LAN retries.
- Power down asks for confirmation and is never offered for the local machine. It connects with the Link SSH certificate and calls the root helper, which permits only systemctl poweroff and only for a peer still listed in the root-owned SSH principals file.
- Power-button pairing prompts have a 3px red border on the notification, persistent overlay, lock-screen overlay and app dialog. The GDM greeter notification is a standard notification and remains unstyled.
- Sandbox screenshots caught two display problems before publishing: non-activatable GNOME menu rows made all machines look disabled (#121), and St ignored CSS opacity on disabled buttons (#122). Both were fixed.
- 71 workspace tests and 18 isolated GNOME Shell checks passed. Source c8e413a, gh-pages 49d241f61; 176 debs, all 174 earlier ones kept.

## 2027-01-01 — Chain Link 0.5.4-1: SSH starts at boot and one entry per machine
- ammonite-link-keygen.service was ordered before ssh.socket. Sockets start before basic.target, but the key generation service starts after it, so systemd deleted the SSH socket job and Thumper had no SSH server after reboot (webaugur/ammonite#123). The key generation service now runs before ssh.service and sshd@.service through package drop-ins. Offline systemd-analyze verify reproduced the old cycle and exited 0 with the new units.
- Chain Link reloads SSH only when the SSH server is active.
- Paired machines exchange one list of hostnames (lowercase and original case), .local names, FQDNs, IP addresses and SSH aliases. The host certificate, managed SSH config and scoped @cert-authority known_hosts entry use the same list. The daemon synchronizes shortly after startup and checks every 30 seconds for address changes (webaugur/ammonite#124).
- ammonite-link ctl hosts shows one entry per machine using Link identity, SSH host keys, authenticated advertised names or aliases explicitly listed together in SSH config (webaugur/ammonite#115). Rewriting a managed SSH block preserves Wake-on-LAN MAC comments (webaugur/ammonite#125).
- 76 workspace tests passed in sandbox-gui. Source f765f97, gh-pages bc15477ea; 178 debs, all 176 earlier ones kept.

## 2027-01-02 — Chain Link 0.5.5-1: paired machines in the Ptyxis new-tab menu
- The Chain Link user daemon maintains a Ptyxis profile for each paired machine with a configured SSH entry. Labels are 🔗 followed by the machine name, and each profile runs ssh with that machine's managed alias (webaugur/ammonite#126).
- Ptyxis 50.1 container providers are internal, so Chain Link uses Ptyxis GSettings profiles. Ptyxis watches profile-uuids and updates the menu without a restart.
- Chain Link records its own profile UUIDs in ~/.local/share/ammonite-link/ptyxis-profiles.json. It preserves user profiles and the default profile, removes its profile when a host is removed, and waits for Ptyxis to create its first local profile.
- The integration is on by default, is skipped when Ptyxis is absent, and can be turned off with ammonite-link ctl ptyxis off.
- 77 workspace tests passed in sandbox-gui with isolated GSettings. Source 6884966, gh-pages 763665158; 180 debs, all 178 earlier ones kept.

## 2027-01-02 — Chain Link 0.5.6-1: automatic Wayland windows over SSH
- ammonite-link now depends on waypipe. Interactive SSH sessions to paired machines, and the 🔗 Ptyxis profiles, forward Wayland application windows to the local screen. Other SSH uses pass through unchanged to /usr/bin/ssh (webaugur/ammonite#128).
- Each forwarded login shell gets a private D-Bus session so single-instance GNOME applications open on the forwarded display. If the remote machine lacks waypipe, the same connection opens an ordinary login shell with a one-line notice.
- Disable with ammonite-link ctl waypipe off.
- 77 workspace tests and 59 waypipe integration checks passed in sandbox-gui. Source 04d3c63, gh-pages c908f1bbd; 182 debs, all 180 earlier ones kept.

## 2027-01-02 — Chain Link 0.5.7-1: ssh host command opens the remote window
- David found that ssh thumper gnome-text-editor opened on Thumper's own screen. The waypipe wrapper only forwarded login shells, so a remote command went to plain ssh (webaugur/ammonite#128).
- Root cause of the earlier forwarding failure: Thumper's remote waypipe server picked the NVIDIA render node and crashed with SIGSEGV in libnvidia-eglcore 580 when GTK bound linux-dmabuf. A GTK4 probe that initializes GTK and exits without mapping a window reproduced it. waypipe --no-gpu avoids it.
- The wrapper now forwards interactive ssh [options] paired-host command, runs the command in the private D-Bus session with the forwarded display, and Chain Link starts waypipe with --no-gpu, including the 🔗 Terminal profiles.
- 77 workspace tests and 68 waypipe sandbox checks passed. Source 38afc33, gh-pages 34204cfac; 184 debs, all 182 earlier ones kept.

## 2027-01-02 — Chain Link 0.5.8-1: input sharing stops asking repeatedly
- Tower showed the portal InputCapture dialog over and over. The daemon gave up on Lan Mouse after an 8 s start wait at login, started it in receive mode before the desktop was up, restarted it in control mode, and removed and re-added a bouncing peer client a minute later; each step created a new portal session (webaugur/ammonite#130).
- GNOME 50's InputCapture portal is version 1, so the grant cannot be saved; the dialog still appears once per login.
- The daemon now waits up to 60 s, never stops a starting unit, waits for the desktop before a control-mode start, and deactivates paused clients instead of removing them. lan-mouse 0.12.0-3 reports enter only after the peer acknowledges and cools down 1 s after a failed visit, stopping enter/leave flapping. Forwarded waypipe sessions now log D-Bus noise to a file.
- 77 workspace tests passed; waypipe sandbox checks 68 ok. Source 1b9e00e, Ammonite 29ff8a972 and 6e6326cba, gh-pages 67be890d6; 187 debs, all 184 earlier ones kept.

## 2027-01-02 — Chain Link 0.5.9-1: folder sharing on pairing
- Pairing can share Documents, Public, or both. Each side stores a per-peer offer (public, documents, both, none; default public), chosen in the pairing dialog, host settings or ammonite-link ctl share (webaugur/ammonite#131).
- Daemons exchange offers and folder paths over the authenticated link every 30 s and after changes. The accessing side keeps its own GTK bookmarks (sftp://ammonite-link-<peer>/<path>, labeled "🔗 Name Public") in ~/.config/gtk-3.0/bookmarks, which Ammonite Shell reads. Public is created if missing.
- Sharing is not a security boundary: the paired certificate already allows a full shell as the same user. A share-only principal is a follow-up.
- Sandbox two-daemon test: 18 checks passed; 79 workspace tests passed. Source f370fc6, gh-pages 7a3368d03; 189 debs, all 187 earlier ones kept.

## 2027-01-02 — Chain Link 0.5.10-1: PipeWire audio sharing
- A paired machine's speakers and microphone appear as "🔗 Name Speakers" and "🔗 Name Microphone", tunneled over the certificate SSH connection (webaugur/ammonite#83).
- The tunnel PipeWire client starts with XDG_RUNTIME_DIR and PIPEWIRE_RUNTIME_DIR set to the daemon's runtime dir, with PIPEWIRE_REMOTE, PULSE_SERVER and PULSE_RUNTIME_PATH removed, so each tunnel connects to its own machine's PipeWire. Both tunnel nodes carry priority.session = 0 so WirePlumber never makes them the default.
- Audio is per machine and per direction, latency is 100 ms, and the link reconnects after the other machine sleeps.
- Sandbox audio test: 25 passed, 0 failed; 81 workspace tests passed. Source b72f5d0, gh-pages 64bceec3f; 191 debs, all 189 earlier ones kept.

## 2027-01-02 — Chain Link 0.5.11-1: clipboard sharing needs the shell extension
- Clips copied on Thumper reached Tower's clipboard history but not its clipboard. Root cause: Tower's Chain Link GNOME Shell extension was installed but not enabled, because the user's own enabled-extensions list overrides the Ammonite default, and only that extension can read and set the clipboard on GNOME Wayland (Mutter has no data-control protocol) (webaugur/ammonite#140).
- ammonite-linkd now enables the extension once per user when it is installed but missing, unless the user turned it off on purpose, and holds a clip received while the extension is not running until it starts. Added ammonite-link ctl clipboard HOST [on|off].
- Sandbox clipboard test: 20 passed, 0 failed; 81 workspace tests passed. Source 0354a5e, gh-pages f69cc05c6; 193 debs, all 191 earlier ones kept.

## 2027-01-02 — Chain Link 0.5.12-1: Chain Link at the top of the power menu
- Chain Link is now the first item in the Ammonite power menu, above Settings, and its separate panel indicator is hidden. It is an inline submenu holding Open Chain Link and the machine rows (webaugur/ammonite#141).
- Each paired machine row has an icon-only terminal button next to Wake that opens Ptyxis with that machine's 🔗 profile.
- Paired Thumper showed as "10.0.0.30". Root cause: its stored host record was saved by IP, so its name field is the address, while its aliases and the peer host recorded at pairing say Thumper. The menu now shows the name, using the same rule as the Ptyxis profile label.
- tests/pair-test.py: three stale checks fixed (power-button pairing grants shell access, certificate pairing writes no authorized_keys line, and D-Bus activation of the installed daemon on the test buses).
- Sandbox menu check passed; 81 workspace tests passed; pair-test 25 passed. Source ec06966, gh-pages 8166c59cb; 195 debs, all 193 earlier ones kept.
