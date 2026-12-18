# Open/Save dialogs: last-location persistence (#33) and selection order (#28)

Package: ammonite-shell 0.4.12-1

## Which component serves Open/Save dialogs

xdg-desktop-portal-gnome 50.0 implements org.freedesktop.impl.portal.FileChooser
by delegating to org.gnome.Nautilus at /org/freedesktop/portal/desktop.
ammonite-replace-nautilus points org.gnome.Nautilus.service at
"/usr/bin/ammonite-shell --gapplication-service", so Ammonite's own
src/nautilus-portal.c and src/nautilus-file-chooser.c draw every portal
Open/Save dialog (Chrome, GTK4, Electron, Flatpak). Both fixes live there.

## #33 Open/Save persistence

Root cause: each dialog starts at $HOME unless the caller passes
current_folder/current_file. Nothing remembered the folder used last time.

Why not $PWD: the working directory and environment belong to one process.
The dialog runs inside the ammonite-shell service, and every app is its own
process; apps started from GNOME Shell inherit the shell's cwd. Changing one
process's cwd cannot reach the next dialog.

Design:
- On accept (Open, Save, Save Files) the directory of the accepted item is
  written to $XDG_STATE_HOME/ammonite/last-dialog-dir (usually
  ~/.local/state/ammonite/last-dialog-dir). The directory
  ~/.local/state/ammonite is created with mode 0700; the file is written with
  g_file_set_contents() (temp file + rename, atomic).
  A chosen folder is stored as itself; a file (or a Save target that does not
  exist yet) stores its parent folder.
- When a dialog opens and the caller gave no folder, or gave $HOME, and no
  SaveFile current_file, the dialog starts in the saved folder if it still
  exists and is a directory. Otherwise it falls back to the old default.
- An explicit current_folder other than $HOME, or current_file, is obeyed.

## #28 Selection order

Root cause: the view selection is a GtkBitset of model positions, and
nautilus_files_view_get_selection() walks it in view/sort order, so the
returned URIs were always alphabetical (or whatever the sort was), not the
click order.

Design (src/nautilus-file-chooser.c):
- The chooser keeps selection_order, a list of the selected files in the
  order they were picked, updated on every slot notify::selection.
- Files no longer selected are dropped; newly selected files are appended.
  Several files arriving at once (Shift+click range, Select All) are appended
  in view order, after earlier picks.
- An automatic selection (the view pre-selecting an item) or an empty
  selection clears the list.
- On accept (Open button or activating a file) the returned files are sorted
  by selection_order; anything not recorded keeps its original order.

## Verification

All tests ran inside ~/.local/bin/sandbox-gui (private HOME, D-Bus, xvfb),
calling the FileChooser portal interface over D-Bus and driving the dialog
with XTest clicks/keys.

Results (patched 0.4.12 build vs installed ammonite-shell 0.4.11-1):

#28, Open dialog with multiple=true in a folder with a.txt b.txt m.txt z.txt:
- click z.txt, Ctrl+click a.txt, Ctrl+click m.txt:
  patched   -> z.txt, a.txt, m.txt
  0.4.11-1  -> a.txt, m.txt, z.txt (view/alphabetical order)
- click z.txt, Ctrl+click a.txt, Ctrl+click m.txt, Ctrl+click a.txt (deselect):
  patched   -> z.txt, m.txt
  0.4.11-1  -> m.txt, z.txt
- click z.txt, Shift+click b.txt (range adds b.txt and m.txt):
  patched   -> z.txt, b.txt, m.txt
  0.4.11-1  -> b.txt, m.txt, z.txt

#33:
- Open dialog 1: navigate to ~/Documents/pick, accept a.txt. Returned
  .../Documents/pick/a.txt. State file written: ~/.local/state/ammonite
  (mode 0700) / last-dialog-dir containing ~/Documents/pick.
- Open dialog 2, no current_folder: patched opens in ~/Documents/pick;
  0.4.11-1 opens in $HOME.
- Open dialog 3, current_folder=$HOME: patched opens in ~/Documents/pick.
- Open dialog, current_folder=~/Documents/pick while the saved folder was
  ~/Documents/other: opened in ~/Documents/pick (explicit folder respected).
- Save dialog, no folder: patched opens in ~/Documents/pick; 0.4.11-1 in $HOME.
- Save dialog, navigate to ~/Documents/other, save new.txt: state becomes
  ~/Documents/other; the next Open dialog opens in ~/Documents/other.
- Saved folder deleted: next Open dialog falls back to $HOME.
