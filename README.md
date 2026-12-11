# Ammonite

**Ammonite** is a fork of GNOME Files (Nautilus 50) that restores the classic GNOME 2 spatial
file-manager experience on GNOME 50 / GTK4: one window per folder, a classic menu bar, a status
bar, freeform icon positioning, per-folder colors and patterns, and an emblems picker. It also
adds read-only ZFS dataset, size and snapshot information in Properties, and runs side by side
with stock Nautilus.

**[Features and screenshots: FEATURES.md](FEATURES.md)**

---

## Install from the APT repository (Ubuntu, amd64)

The `ammonite-shell` package installs `/usr/bin/ammonite-shell` side by side with stock Nautilus
(no shared file paths, no `Replaces`/`Conflicts`):

```sh
sudo install -d -m 0755 /etc/apt/keyrings
curl -fsSL https://webaugur.github.io/ammonite/ammonite-archive-keyring.gpg | sudo tee /etc/apt/keyrings/ammonite-archive-keyring.gpg >/dev/null
echo "deb [arch=amd64 signed-by=/etc/apt/keyrings/ammonite-archive-keyring.gpg] https://webaugur.github.io/ammonite stable main" | sudo tee /etc/apt/sources.list.d/ammonite.list
sudo apt update
sudo apt install ammonite-shell
```

Then run `ammonite-shell`, or start **Ammonite** from the app grid. ZFS dataset information in
Properties is optional and uses `zfsutils-linux` (Recommends).

### Optional: make Ammonite the system file manager

Three modes:

| Mode | Package | Stock `nautilus` | Going back |
| --- | --- | --- | --- |
| Side by side | `ammonite-shell` | installed, untouched | `sudo apt remove ammonite-shell` |
| Non-destructive takeover | `ammonite-replace-nautilus` | stays installed; launcher, Files desktop entry and D-Bus services diverted with `dpkg-divert` | `sudo apt remove ammonite-replace-nautilus` restores every original file |
| Full APT replacement | `ammonite-purge-nautilus` | removed (`Conflicts`/`Replaces: nautilus`); the addon `Provides: nautilus (= 1:50.0)` so `ubuntu-desktop-minimal` and `xdg-desktop-portal-gnome` (`nautilus (>= 47~beta)`) stay installed | `sudo apt install nautilus` (APT removes the addon) |

```sh
sudo apt install ammonite-replace-nautilus     # keep nautilus installed, divert to Ammonite
sudo apt remove ammonite-replace-nautilus      # restore stock Nautilus

sudo apt install ammonite-purge-nautilus       # remove stock nautilus, Ammonite provides it
sudo apt install nautilus                      # restore stock Nautilus
```

Both addons make `/usr/bin/nautilus`, `org.gnome.Nautilus.desktop` (the folder handler) and the
`org.freedesktop.FileManager1` / `org.gnome.Nautilus` D-Bus service files start `ammonite-shell`, and
install the marker `/usr/share/ammonite/replace-nautilus` so `ammonite-shell` claims those bus names.
They conflict with each other. `nautilus-data` stays installed because `ammonite-shell` depends on it.
Build them with `packaging/build-replace-nautilus-deb.sh` and `packaging/build-purge-nautilus-deb.sh`.

Build the main package with `packaging/build-deb.sh` (output in `packaging/out/`) and publish it to the
`gh-pages` branch with `packaging/publish-apt.sh --push`.

---

## Upstream Nautilus README

# Ammonite Desktop (optional, GNOME Shell 50)

`ammonite-desktop` replaces Ubuntu's DING desktop icons with Ammonite itself: the
`ammonite-desktop@webaugur.com` GNOME Shell extension starts `ammonite-shell --desktop`
(a chrome-free, transparent window showing `~/Desktop` in the freeform icon canvas) and
pins it below all windows, on every workspace, sized to the primary monitor's work area and
hidden from Alt+Tab, the dock and the overview. Folders opened from the desktop open in
normal Ammonite spatial windows.

```sh
sudo apt update && sudo apt install ammonite-desktop
# per user, after logging out and back in (Wayland loads new extensions at login):
gnome-extensions disable ding@rastersoft.com && gnome-extensions enable ammonite-desktop@webaugur.com
# back to DING:
gnome-extensions disable ammonite-desktop@webaugur.com && gnome-extensions enable ding@rastersoft.com
```

`ammonite-shell --desktop` / `ammonite-shell --close-desktop` open and close the desktop by hand
(the desktop runs as its own instance, `com.webaugur.Ammonite.Desktop`). Alt+F4 and Ctrl+W
never close it.

# nautilus
[![Pipeline status](https://gitlab.gnome.org/GNOME/nautilus/badges/main/pipeline.svg)](https://gitlab.gnome.org/GNOME/nautilus/commits/main)
[![coverage report](https://gitlab.gnome.org/GNOME/nautilus/badges/main/coverage.svg)](https://gitlab.gnome.org/GNOME/nautilus/commits/main) 

This is the project of the [Files](https://apps.gnome.org/Nautilus/) app, a file browser for
GNOME, internally known by its historical name `nautilus`.

## Supported version
Only the latest version of Files as provided upstream is supported. Try out the [Flatpak nightly](https://welcome.gnome.org/en/app/Nautilus/#installing-a-nightly-build) installation before filling issues to ensure the installation is reproducible and doesn't have downstream changes on it. In case you cannot reproduce in the nightly installation, don't hesitate to file an issue in your distribution. This is to ensure the issue is well triaged and reaches the proper people.

## Runtime dependencies
- [Bubblewrap](https://github.com/containers/bubblewrap) installed. Used for security reasons.
- [LocalSearch](https://gitlab.gnome.org/GNOME/localsearch) properly set up and with all features enabled. Used for fast search and metadata extraction, starred files and batch renaming.
- [xdg-user-dirs-gtk](https://gitlab.gnome.org/GNOME/xdg-user-dirs-gtk) installed.  Used to create the default bookmarks and update localization.

## Discourse

For more informal discussion we use [GNOME Discourse](https://discourse.gnome.org/tags/nautilus) in the Applications category with the `nautilus` tag. Feel free to open a topic there.

## Extensions

Documentation for the libnautilus-extension API is available [here](https://gnome.pages.gitlab.gnome.org/nautilus/).  Also, if you are interested in developing a Nautilus extension in Python you should refer to the [nautilus-python](https://gnome.pages.gitlab.gnome.org/nautilus-python/) documentation.

## How to report issues

Report issues to the GNOME [issue tracking system](https://gitlab.gnome.org/GNOME/nautilus/issues).

## Feature requests

Files is a core compoment of the GNOME desktop experience. As such, any changes in behavior or appearance only happen in accordance with the [GNOME design team][design-team].

For major changes, it is best to start a discussion on [discourse] and reach out on the [#gnome-design matrix room][design-room], and only involve the issue tracker once agreement has been reached.

In particular mockups must be approved by the design team to be considered for implementation.

For enhancements that are limited in scope and well-defined, it is acceptable to directly open an issue using the shortcoming template.

[design-team]: https://gitlab.gnome.org/Teams/Design
[discourse]: https://discourse.gnome.org/tag/nautilus
[design-room]: https://matrix.to/#/#gnome-design:gnome.org
