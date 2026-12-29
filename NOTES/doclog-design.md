# doclog as Ammonite's search

Status: design, 2026-12-29. Epic #92. Nothing here is implemented yet.

David asked for doclog to ship as part of Ammonite and replace Ubuntu's search daemons, and for the
menu help system (ammonite-help) to be part of Ammonite and pull from doclog.

## 1. Current state

| Part | Where on Tower5810 | State |
|---|---|---|
| CLI | ~/Documents/Grok_Automation/doclog | Local git repo, branch main, 2 commits (9db383b, 2026-12-11), clean, no remote, no LICENSE |
| Search provider | ~/Documents/Grok_Automation/doclog-search-provider | Not under version control |
| Catalogue | ~/Documents/.doclog/doclog.db | SQLite, WAL, schema 1, 746 MB, 565,392 entries, 235 annotated, 549 events |
| Search index | ~/.cache/doclog-search/fts.db | 208 MB FTS5 sidecar, rebuildable |

- bin/doclog is one 1,564-line Python 3 file using only the standard library, with 19 unittest cases.
  Commands: add, annotate, scan, search, list, show, stats, zfs, export, events. Common flags --db,
  --root, --actor. Env: DOCLOG_DB, DOCLOG_ROOT, DOCLOG_ACTOR, DOCLOG_WHO. Exit codes 0, 2, 3.
- Tables: entries (path is relative to the root and UNIQUE), events (append-only by trigger), scans,
  meta, zfs_pools, zfs_datasets, zfs_snapshots, entries_fts (trigram).
- The provider is D-Bus activated as org.local.DoclogSearchProvider (/org/local/DoclogSearchProvider,
  org.gnome.Shell.SearchProvider2) and exits after 10 idle minutes. doclog-search-reindex.path watches
  the database and its WAL; doclog-search-reindex.service replays new events into the sidecar.
- Installed as symlinks in ~/.local/bin plus files in ~/.config/systemd/user and ~/.local/share. The
  .ini that GNOME Shell actually reads is under ~/.local/share/flatpak/exports/share.
- There is no scheduled scan. The last full scan ran on 2026-12-11; since then only explicit add and
  annotate calls have updated the catalogue.

### Machine-specific assumptions

1. Default root is the literal ~/Documents, ignoring XDG user dirs. The provider hard-codes the same
   path and ignores DOCLOG_ROOT.
2. One root per database. Paths are relative, so pointing an existing database at another root would
   mark most entries removed.
3. The database lives inside the indexed tree (David's choice on 2026-12-11).
4. Scans cross only into ZFS mounts. Other mounts are recorded as one collapsed entry.
5. The first scan must be run by hand with --baseline. The baseline note names ~/Documents.
6. A scan holds one write transaction for its whole run, while other writers wait only 5 s.
7. Hidden files are indexed, all xattrs are stored, and git runs with safe.directory=*.
8. The systemd path unit, D-Bus file and .desktop file contain /home/user paths. The provider launches
   nautilus and ptyxis directly and assumes doclog is on PATH.
9. The README carries Tower5810 history (ZFS move dates, bot names).

## 2. What depends on localsearch and tinysparql

Checked on Tower5810 (Ubuntu 26.04, localsearch 3.11.2, tinysparql 3.11.0, GNOME 50).

| Package | Installed hard dependents | Effect |
|---|---|---|
| localsearch | nautilus | Removing it also removes nautilus and ammonite-replace-nautilus. ubuntu-desktop-minimal and xdg-desktop-portal-gnome need nautilus; apt satisfies them with ammonite-purge-nautilus. Plain removal does not add ammonite-tracker-schemas |
| tinysparql | localsearch | CLI tools and the on-demand tinysparql-xdg-portal-3 for sandboxed apps |
| libtinysparql-3.0-0 | ammonite-shell, nautilus, localsearch and extractors, tinysparql, dev packages | Must stay while ammonite-shell links it |

- ammonite-desktop depends on none of these, nor on ubuntu-desktop-minimal or nautilus.
- ammonite-shell-all accepts ammonite-purge-nautilus | ammonite-replace-nautilus.
- ammonite-purge-nautilus provides nautilus. `apt-get -s install ammonite-purge-nautilus
  ammonite-tracker-schemas` on Tower5810 removes only ammonite-replace-nautilus, nautilus and
  localsearch.
- ammonite-shell calls g_settings_new("org.freedesktop.Tracker3.Miner.Files") at startup, so the
  schema must exist. ammonite-tracker-schemas (#47) supplies it and conflicts with localsearch.
- The Live image already excludes nautilus and localsearch this way.
- On Tower5810 the localsearch units have been masked per user since 2026-12-11.
- Not installed here but dependent in the archive: gnome-music, bijiben, brasero, rygel-localsearch,
  polari, netatalk, kylin-burner. grilo-plugins-0.3 and gnome-usage link the library.

### Functionality without localsearch

| Area | Today without localsearch | Plan |
|---|---|---|
| GNOME Shell file results | localsearch has no provider. Results come from Nautilus's provider, whose .ini (nautilus-data) calls /org/gnome/Nautilus/SearchProvider while ammonite-shell exports /com/webaugur/Ammonite/SearchProvider | doclog provider; disable the Nautilus one |
| ammonite-shell folder search | Works by filename through the simple scan, slower on big trees | doclog engine, simple scan as fallback |
| ammonite-shell global search | Only recent files (global = localsearch + recent) | doclog engine |
| Open/Save dialogs | Portal dialogs are drawn by ammonite-shell, so same as above. GTK 4's own chooser has no tracker code; GTK 3's only knows Tracker 1 | Covered by the ammonite-shell engine |
| Content search | Gone | Not in v1; documented gap |
| Starred files | Stored through localsearch, unavailable | Local store in ammonite-shell |
| Batch-rename metadata tags | Unavailable | Hide or read directly |
| Settings > Search | Provider toggles keep working. The Search Locations page edits Tracker settings | Document; later a doclog settings page |
| Other providers (Settings, Calculator, Characters, Clocks, Boxes, Software, Seahorse) | Unaffected | Leave alone |

## 3. Generalization (#94, #95)

- Config: /etc/doclog/doclog.toml, overridden by $XDG_CONFIG_HOME/doclog/config.toml. Order: flags,
  DOCLOG_* env, user config, system config, defaults.
- Default roots: the XDG Documents, Desktop, Downloads, Music, Pictures and Videos folders. A root
  equal to $HOME is ignored. Users can add roots.
- New catalogues: $XDG_DATA_HOME/doclog/. Each root keeps its own schema 1 database, so relative paths
  and ids keep their meaning. The primary root (Documents) answers plain `doclog` commands; an
  absolute path selects its root's catalogue. The search sidecar merges all of them.
- Legacy detection: if ~/Documents/.doclog/doclog.db exists and no config says otherwise, use it in
  place with the 1.0 scan rules.
- Scans: automatic baseline for new catalogues, batched commits, configurable exclusions. Mounts are
  not crossed by default except ZFS child datasets. ZFS tables stay and are empty elsewhere.
- Multi-user: everything runs as the user. No system daemon and no shared index.
- Privacy: 0700 directories and 0600 files. Skip hidden files, credential-like names and folders with
  .doclogignore. Strip credentials from git remotes, keep only allowlisted xattrs, and don't run git
  in repos owned by others. No network access. An off switch in config.
- Compatibility: all commands, flags, env vars, exit codes, JSON keys and schema 1 columns stay.
  Changes to the schema are additive.

## 4. Indexing and packaging (#96, #98)

Package name: ammonite-doclog. `doclog` is free in the configured apt sources, but the ammonite-
prefix matches the other components. The command stays `doclog`.

- /usr/bin/doclog and /usr/lib/ammonite-doclog/
- /usr/lib/systemd/user/doclog-index.service and doclog-index.timer, with ConditionUser=!@system,
  Nice=19 and idle IO. Debounced inotify updates, a periodic reconciling scan, and the sidecar refresh
  in the same service.
- /usr/share/dbus-1/services/com.webaugur.Doclog.service
- /usr/share/gnome-shell/search-providers/com.webaugur.Doclog.search-provider.ini and a hidden
  com.webaugur.Doclog.desktop
- Depends: python3, python3-gi, gir1.2-glib-2.0. Suggests: git.
- respin-latest.sh in ammonite-live installs the newest deb of every pool package, so the first
  publication also reaches the Live image. Indexing stays off in the Live session by default.

## 5. Query API and sources (#97)

One service on the session bus, com.webaugur.Doclog at /com/webaugur/Doclog, serves both
org.gnome.Shell.SearchProvider2 and com.webaugur.Doclog.Search1:

    Search(s query, a{sv} options) -> aa{sv}   options: limit, sources, types, under
    Get(as ids) -> aa{sv}
    Activate(s id, a{sv} options) -> b
    ListSources() -> aa{sv}

Result keys: id, source, type, title, path, description, who, what, why, origin, icon, score. Ids are
stable and namespaced by source. `doclog query --json` exposes the same results for scripts.
Consumers never open the SQLite files.

Sources are declared by root-owned manifests in /usr/share/doclog/sources.d/<name>.toml:

    name = "ammonite-link"
    data = "$XDG_DATA_HOME/ammonite-link/search-hosts.json"
    format = "ammonite-link-search"
    max_version = 1
    types = ["host"]
    activate = ["ammonite-link", "/usr/bin/ammonite-link"]
    placement = "before-files"

This consumes the #91 host export as specified. Other producers use format "doclog-source" with the
same record shape (id, type, name, description, keywords, icon, activate) under
$XDG_DATA_HOME/doclog/sources/<name>.json. Files are replaced atomically and reread when they change.
Matching is case-insensitive substring matching on keywords, so IP addresses work. Activation runs
argv without a shell and only if argv[0] is in the manifest. Bad or missing sources are ignored.

## 6. ammonite-help (#101)

ammonite-help 0.1.2-1 is already published and required by ammonite-desktop, which also enables
ammonite-help@webaugur.com and sets show-panel-button=true. That extension draws the "?" panel button
and binds the Sun Help key, Super+/ and Menu. Its source is local-only and the 0.1.2 changes are
uncommitted, so saving it comes first.

- A DoclogProvider (HelpProvider) implements search() over Search1 for 3+ characters, about 5 results,
  with a timeout near 150 ms. discover() returns nothing.
- kind "file", title from the result, path and who/what/why shown on two lines. The HUD needs a change
  because it shows only one subtitle today.
- Activation calls Search1.Activate.
- ProviderRegistry.find() must also resolve items returned only by search(). Today those fail with
  "unknown item", which already hits apropos results.
- Ranking keeps doclog hits even when the match is in a field it doesn't inspect, below menu items.
- Without doclog the provider reports unavailable and adds nothing. No package dependency.
- The D-Bus boundary lets a later top-menubar merge reuse it.

## 7. Replacing localsearch (#100, #102)

Order matters: ammonite-shell needs its doclog engine before localsearch is turned off for everyone.

1. ammonite-desktop depends on ammonite-doclog.
2. In /etc/dconf/db/local.d, ammonite-desktop's existing defaults mechanism:
   [org/gnome/desktop/search-providers] disabled=['org.gnome.Nautilus.desktop'] and doclog in
   sort-order. This is safer than diverting nautilus-data's .ini.
3. Default for existing installs: mask the units with package-owned /etc/systemd/user/<unit> ->
   /dev/null links for localsearch-3, localsearch-control-3, localsearch-writeback-3 and
   tinysparql-xdg-portal-3. gnome-session-services.target pulls localsearch in and D-Bus activates it;
   the units have no [Install] section, so presets have no effect. Masking leaves every package
   dependency intact. A drop-in with ConditionPathExists= is an equivalent alternative.
4. Full removal: ammonite-purge-nautilus plus ammonite-tracker-schemas, as on the Live image. A
   Conflicts: localsearch on ammonite-desktop would force that switch on replace-nautilus systems or
   break the upgrade, so it stays out of ammonite-desktop and ammonite-doclog.

## 8. Migration (#99)

1. Back up doclog.db with the SQLite backup API. Record counts, max ids and a checksum over annotated
   rows and events.
2. Rehearse on a copy and compare output of the commands bots use.
3. Until cutover the packaged units and provider stay inactive for users with the legacy install.
4. At cutover write a user config pinning root ~/Documents, the existing database and legacy rules.
   Stop the legacy path unit and remove the legacy files listed in section 1. The database is not
   moved or rewritten.
5. Build the new sidecar, run one catch-up scan, and verify counts.
6. Rollback restores the legacy files; the database remains readable by 1.0.
