# Ammonite Features

**Ammonite** is a fork of GNOME Files (Nautilus 50, branch `gnome-50`) that brings back the
classic GNOME 2 spatial file-manager experience on GNOME 50 / GTK4 / libadwaita, and adds a few
things classic Nautilus never had. It runs side by side with the stock file manager.

This document has two parts:

- [Part 1: Restored Classic GNOME 2 Features](#part-1--restored-classic-gnome-2-features-reverted-from-modern-nautilus)
- [Part 2: New Additions and Improvements](#part-2--new-additions--improvements-beyond-classic-nautilus)

Most per-folder and per-file settings are stored in **GVfs metadata** (visible with
`gio info -a metadata::<key> <path>`), the same mechanism GNOME 2 Nautilus used for icon
positions, emblems and backgrounds. App-wide toggles are **GSettings** keys under
`com.webaugur.ammonite.preferences` (for the `gsettings` CLI add
`--schemadir ~/.local/opt/ammonite/share/glib-2.0/schemas`).

The screenshots below come from Ammonite's Xvfb test runs on Tower5810.

---

## Part 1 — Restored Classic GNOME 2 Features (Reverted from Modern Nautilus)

### 1. True Spatial Mode

![Ammonite spatial window with menubar, Places sidebar, path bar and status bar](docs/screenshots/spatial-window.png)

GNOME 2 Nautilus was a *spatial* file manager: every folder was its own object with its own
window, and that window remembered how you left it. Later Nautilus versions moved to the
"browser" model, and modern Nautilus is browser/tab only.

Ammonite restores spatial behaviour (on by default):

- **One window per folder.** Opening a folder that is already open raises its existing window
  instead of opening a second one (*focus-if-open*). This applies to double-click / Enter, the
  Places sidebar, the path bar, **Go > Open Parent**, `ammonite /path` and D-Bus opens.
- **Close parent.** **Shift+double-click** or **middle-click** on a folder opens it and closes
  the window you came from, as in GNOME 2.
- **Per-folder window state.** Each local folder remembers its window size, view mode
  (icon/list), zoom level and scroll position, restored the next time it is opened.
- **View > Spatial Mode** turns spatial mode on or off for every open window at once;
  **View > Open in Browser Window** opens the current folder in a browser-style window without
  changing the global setting.
- **Modern chrome kept.** Spatial windows keep the Places sidebar, the sidebar toggle button
  (also F9) and the modern toolbar with back/forward and the path bar. The tab bar is hidden and
  New Tab is disabled in spatial mode.

| Where | Key | Meaning |
|---|---|---|
| GSettings | `spatial-mode` (default `true`) | Spatial mode on/off |
| Folder metadata | `ammonite-spatial-window-geometry` | `WxH` (Wayland does not let clients set x/y) |
| Folder metadata | `ammonite-spatial-view-mode` | `icon` or `list` |
| Folder metadata | `ammonite-spatial-zoom-level` | Zoom level |
| Folder metadata | `ammonite-spatial-scroll-y` | Vertical scroll position |

### 2. Classic Top Menubar

![Classic menubar: File, Edit, View, Go, Places, Help](docs/screenshots/spatial-menubar.png)

Modern Nautilus replaced the menu bar with header-bar buttons and popover menus. Ammonite brings
back a classic menu bar across the top of every window:

- **File**: New Window, New Tab, New Folder, Open, Properties, Folder Properties, Close, Close All Windows
- **Edit**: Undo, Redo, Cut, Copy, Paste, Folder Background…, Rename…, Move to Trash, Select All, Invert Selection, Preferences
- **View**: Reload, Zoom In/Out/Normal Size, Icon View / List View, Arrange Items Manually, Keep Aligned, Clean Up, Clean Up Selection, Clean Up By (Name, Size, Type, Date Modified), Reset Icon Positions, Show Hidden Files, Show Menu Bar, Show Status Bar, Spatial Mode, Open in Browser Window
- **Go**: Back, Forward, Open Parent
- **Places**: Home, Desktop, Documents, Downloads, Trash
- **Help**: Contents, Keyboard Shortcuts, About Ammonite

![View menu showing the manual layout, bar, and spatial mode toggles](docs/screenshots/menubar-view-menu.png)

**View > Show Menu Bar** hides or shows it (GSettings `show-menubar`, default `true`).

**Optional GNOME top-panel global menubar.** Ammonite also exports the same menu bar through
GTK's `org.gtk.Menus` / `org.gtk.Actions` interfaces. The `slot.*` and `view.*` actions are
mirrored as `win.slot.*` / `win.view.*` so they are reachable over D-Bus. When the companion
extension [`top-menubar@webaugur.com`](https://github.com/webaugur/gnome-top-menubar) owns
`com.webaugur.TopMenubar` on the session bus, the in-window menu bar hides and the menu appears
in the GNOME top panel; when the extension is disabled, the in-window bar comes back.

### 3. Bottom Status Bar

![Status bar showing item count and free space](docs/screenshots/spatial-status-bar.png)

Modern Nautilus removed the status bar. Ammonite restores it at the bottom of the window:

- **N items** when nothing is selected, or a selection summary such as
  `"bravo.txt" selected (10 bytes)` / `N items selected (size)`.
- **Free space** on the current filesystem (`Free space: 8.2 GB`).
- **View > Show Status Bar** toggles it (GSettings `show-statusbar`, default `true`).
- While the status bar is shown, upstream's floating selection overlay is suppressed so the
  selection text is not shown twice.

(The GNOME 2 parent-folder popup at the bottom left was restored at first and then removed at
David's request; the Places sidebar and path bar cover that navigation.)

### 4. Freeform / Manual Icon Positioning

![Icons placed freely on a patterned folder background](docs/screenshots/freeform-icon-canvas.png)

In GNOME 2 you could put icons anywhere in a folder ("Arrange Items > Manually"). Modern
Nautilus only offers a sorted grid. Ammonite restores the freeform icon canvas for **Icon View**
in local folders with up to 500 items (larger folders, and search/recent/starred/trash, fall
back to the normal grid automatically):

- **View > Arrange Items Manually** switches the folder between the sorted grid and the
  freeform canvas. Icons without a saved position are placed in the first free grid slot;
  manually placed icons stay where you put them.
- **Drag** icons anywhere. **View > Keep Aligned** snaps dropped icons to the grid.
- **Clean Up commands** (Classic Mac OS / GNOME 2 style), in **View** and in the
  right-click menu on empty space in manual Icon View:
  - **Clean Up** snaps every icon to the nearest free grid cell, keeping roughly where
    you put it. Icons are placed closest-first (top-left first on ties), so none overlap.
  - **Clean Up Selection** does the same for the selected icons only. It is enabled when
    at least one item is selected, and leaves unselected icons where they are (they block
    the cells they cover). Right-clicking empty space on the manual canvas keeps the
    selection, so this works from the background menu too.
  - **Clean Up By > Name / Size / Type / Date Modified** re-packs all icons into tidy grid
    rows sorted by that criterion, with folders first when *Sort folders before files* is
    on and name as the tie-breaker.
  - **Reset Icon Positions** forgets every saved icon position in the folder, so the icons
    go back to the default auto-placed grid.
  - All of these are enabled only while the folder is in manual layout.
- **Rubber-band selection** from empty space; Ctrl/Shift extends the selection. Ctrl+click,
  Shift+click, double-click, Shift+double-click (close parent), middle-click and right-click
  menus work as in the grid view. Emblems, thumbnails, folder backgrounds and zoom are drawn by
  the same grid cells.

| Where | Key | Meaning |
|---|---|---|
| Folder metadata | `ammonite-icon-view-auto-layout` | `false` = manual layout; absent or `true` = grid |
| Folder metadata | `ammonite-icon-view-keep-aligned` | `true` = snap to grid on drop |
| File metadata | `ammonite-icon-position` | `x,y` in pixels |
| File metadata | `nautilus-icon-position` | Legacy GNOME 2 key, read as a fallback, never written |

| View menu | Rubber-band selection |
|---|---|
| ![View menu with Arrange Items Manually checked](docs/screenshots/menubar-view-menu.png) | ![Rubber-band selection on the freeform canvas](docs/screenshots/freeform-rubberband-selection.png) |

![After Clean Up by Name](docs/screenshots/freeform-cleaned-up-by-name.png)

*After **Clean Up by Name**.*

Known limits: dragging icons out of the canvas or onto a folder icon inside it is not supported
in manual mode; per-icon Stretch is not implemented; arrow keys follow model order; positions are
not rescaled when the zoom changes (use Clean Up by Name).

### 5. Per-Folder Backgrounds: Classic Colors and Patterns

![Folder Background dialog with Colors and Patterns](docs/screenshots/folder-background-dialog.png)

GNOME 2 Nautilus let you drag colors and patterns from the *Backgrounds and Emblems* dialog onto
a folder. Modern Nautilus has no per-folder backgrounds. Ammonite restores them:

- Open **Edit > Folder Background…**, or **Properties > Background** on a folder.
- **Colors**: six preset swatches plus **Custom Color**.
- **Patterns**: **Custom Pattern** (choose any image, tiled behind the files) and the optional
  **classic GNOME 2 pattern pack** of 28 tiled patterns as clickable swatches. The pack is
  installed by default (`meson configure -Dpattern-pack=false` leaves it out) into
  `<prefix>/share/ammonite/patterns/`; patterns you add to
  `~/.local/share/ammonite/patterns/` are listed too. If no patterns are found, the swatch grid
  is hidden. See [data/patterns/README.md](data/patterns/README.md) for provenance.
- **Reset to Default** clears the folder's background.
- Label colors adapt to the background's brightness so names stay readable. Changes apply live.

| Where | Key | Meaning |
|---|---|---|
| Folder metadata | `ammonite-background-color` | CSS color, e.g. `rgb(227,238,250)` |
| Folder metadata | `ammonite-background-image` | Pattern/image URI, tiled |

The freeform canvas screenshots above show the `blue_ridge` pattern applied to a folder.

### 6. Properties Emblems Picker

| Emblems page (top) | Emblems page (scrolled) |
|---|---|
| ![Emblems picker](docs/screenshots/emblems-picker-top.png) | ![Emblems picker scrolled, Library emblem on](docs/screenshots/emblems-picker-scrolled.png) |

Modern Nautilus still *reads* and draws `metadata::emblems`, but it no longer offers a way to
set them. Ammonite adds an **Emblems** row to Properties for files and folders, which opens an
Emblems page with a switch for each emblem and **Clear All Emblems**.

- **Dynamic discovery:** the list comes from the active icon theme
  (`gtk_icon_theme_get_icon_names()`, every `emblem-*` icon), so it includes custom emblems you
  install, for example in `~/.local/share/icons/hicolor/scalable/emblems/`. Symbolic-only
  emblems are listed; cloud-sync overlays (Dropbox, Insync) are hidden unless already set.
  Emblems already set on an item stay listed even if the theme lacks them, so they can be
  switched off.
- Stored in GVfs metadata `emblems` (keywords with or without the `emblem-` prefix are matched).
  With several items selected, a switch is on only if all of them have the emblem.

![Properties with Emblems and Background rows](docs/screenshots/properties-emblems-background-rows.png)

---

## Part 2 — New Additions & Improvements Beyond Classic Nautilus

### 1. Side-by-Side Coexistence & Identity

<img src="docs/screenshots/ammonite-app-icon.png" alt="Ammonite app icon" width="96">

- Own application ID **`com.webaugur.Ammonite`**, binary **`ammonite-shell`**, and own GSettings
  schemas `com.webaugur.ammonite.*`, so Ammonite never shares settings or D-Bus identity with
  stock Nautilus.
- Installs under **`~/.local/opt/ammonite`** (binary `bin/ammonite-shell`, with `~/.local/bin/ammonite-shell` and the legacy `~/.local/bin/ammonite` symlinked to it) and does
  not touch `/usr/bin/nautilus`.
- Does not install the `org.freedesktop.FileManager1` service or the GNOME Shell search
  provider, so stock Nautilus keeps those roles. Ammonite only claims `FileManager1` if
  `AMMONITE_CLAIM_FILEMANAGER1` is set.
- Custom Ammonite icon set (PNG sizes 16–512 plus a symbolic icon) replaces the upstream
  Nautilus icons.
- Branding: About dialog, desktop entry and `--version` say *Ammonite* ("based on GNOME
  nautilus"), while legal attribution to the Nautilus authors is kept.
- **Default folder handler is optional.** The desktop entry installed by the build declares no
  `MimeType`, so installing Ammonite does not make it the default for folders. If you want it as
  the default, it can be chosen as the `inode/directory` handler.

### 2. Opportunistic Read-Only ZFS Integration

Ammonite uses ZFS information when it is available, but never depends on it. The ZFS features
appear only for a single local item whose filesystem is `zfs` **and** when the `zfs` command is
in `PATH`. On other filesystems (for example `/tmp`) nothing ZFS-related is shown and no process
is started. Everything is read-only.

#### ZFS Dataset Properties subpage

![ZFS Dataset subpage](docs/screenshots/zfs-dataset-page.png)

Properties gets a **ZFS** row that opens a **ZFS Dataset** page filled from an asynchronous
`zfs get`:

- **Dataset**: dataset name, mountpoint (from the mount table), and scope ("Dataset
  mountpoint" or "Subfolder of … — properties apply to the whole dataset").
- **Storage & Compression**: compression (with source), compression ratio, record size, access
  time, deduplication, encryption, snapshot directory.
- **Space & Quotas**: used, referenced, available, quota, refquota.

#### Instant ZFS Dataset Size

![Properties of a ZFS dataset mountpoint showing the instant size and Count Items](docs/screenshots/zfs-instant-dataset-size.png)

For a ZFS dataset mountpoint such as `~/Documents`, Properties normally walks the whole tree to
compute the size and item count, which is slow for large datasets. Ammonite skips that
automatic recursive walk and shows the dataset size straight from ZFS:
**`<logicalreferenced> (<referenced> on disk)`**, for example `569G (477G on disk)`. A
**Count Items** button runs the normal deep count on demand. If `zfs get` fails, the normal
count runs as a fallback. Ordinary subfolders keep the normal count.

#### Read-Only ZFS Snapshots

| Dataset with a snapshot | Dataset without snapshots |
|---|---|
| ![Snapshots list with refactor-2026-10-25](docs/screenshots/zfs-snapshots-list.png) | ![Snapshots section showing No snapshots](docs/screenshots/zfs-snapshots-none.png) |

The bottom of the ZFS Dataset page has a **Snapshots** section listing up to the 20 newest
snapshots (from `zfs list -t snapshot`), each with its creation time and used size ("Showing 20
most recent of N snapshots" when there are more; "No snapshots" when there are none). Clicking
a snapshot opens that folder inside the snapshot
(`<mountpoint>/.zfs/snapshot/<snap>/<subpath>`) in Ammonite, even when `snapdir` is hidden.

### 3. Upstream Nautilus 50 Hardening & Bug Fixes

Commit `233c201de` fixes seven issues found in an audit of the fork base
([issues #1–#7](https://github.com/webaugur/ammonite/issues?q=is%3Aissue)):

| Issue | Area | Fix |
|---|---|---|
| #1 | Shell search provider `GetResultMetas` | Register the request before `nautilus_file_list_call_when_ready()`, whose callback can run synchronously and free it (use-after-free). |
| #2 | Shell search provider `GetResultMetas` | Look up the requested ID, then the canonical URI; fall back to a placeholder meta, so the reply always has one meta per ID and never a NULL. |
| #3 | `ShowItemProperties` (FileManager1) | Return early on an empty URI list; connect to the real `destroy` signal instead of `destroyed`; hold the app only once a window exists. |
| #4 | D-Bus Undo/Redo | Hold the application until undo/redo actually finishes (new `undo-finished` signal) instead of until it starts; `handle_move_uris2()` now completes with `complete_move_uris`. |
| #5 | Send by Email | Use weak references in the archive/portal callbacks, free leaked `g_file_get_path()` results, and show an error dialog when the temporary directory cannot be created. |
| #6 | Archive extraction | Skip the free-space check when the filesystem reports no free-space info or is ramfs, matching the copy path. |
| #7 | `nautilus_launch_application_by_uri` | Free the `GError` and show a "Could not open with …" dialog on failure. |

### 4. Companion GNOME 50 Top-Panel Menubar Extension

The reusable GNOME Shell extension **`top-menubar@webaugur.com`**
([webaugur/gnome-top-menubar](https://github.com/webaugur/gnome-top-menubar)) draws the exported
menubar of the focused GTK application in the GNOME top panel. It owns
`com.webaugur.TopMenubar` while enabled, which is how Ammonite knows to hide its in-window menu
bar (see [Classic Top Menubar](#2-classic-top-menubar)).
