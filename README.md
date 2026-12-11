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

### Optional: make Ammonite the system file manager (replaces Nautilus)

```sh
sudo apt install ammonite-replace-nautilus     # optional addon
sudo apt remove ammonite-replace-nautilus      # restore stock Nautilus
```

The addon uses `dpkg-divert` (no `Conflicts`/`Replaces`), so stock `nautilus` stays installed.
It diverts `/usr/bin/nautilus`, `org.gnome.Nautilus.desktop` (the folder handler) and the
`org.freedesktop.FileManager1` / `org.gnome.Nautilus` D-Bus service files to `ammonite-shell`; removing
it puts every original file back. Build it with `packaging/build-replace-nautilus-deb.sh`.

Build the main package with `packaging/build-deb.sh` (output in `packaging/out/`) and publish it to the
`gh-pages` branch with `packaging/publish-apt.sh --push`.

---

## Upstream Nautilus README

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
