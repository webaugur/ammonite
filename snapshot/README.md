# ammonite-snapshot

Minimal Rust ZFS snapshot manager for Ammonite OS. It replaces `sanoid` (and its
Perl dependency chain) for Time Slider rolling snapshots.

- Same snapshot names as sanoid: `autosnap_YYYY-MM-DD_HH:MM:SS_<tier>` in UTC,
  `<tier>` = `frequently`, `hourly`, `daily`, `weekly`, `monthly`, `yearly`, so
  `ammonite-time-slider` finds old and new snapshots the same way.
- Same scheduling and retention rules as sanoid (preferred times, "older than
  retention x period AND more than retention snapshots of that tier").
- Reads `/etc/ammonite/snapshot.conf` (sanoid.conf syntax). If that file lists no
  datasets, falls back to `/etc/sanoid/sanoid.conf`.
- Only touches `autosnap_*` snapshots. Never touches manual, `beadm-*`,
  `nanny-*`, `zbm-*` or ammonite-zboot snapshots.
- Supports `use_template`, `recursive = yes|zfs`, `process_children_only`,
  `skip_children`, `prune_defer`, `path`.
- Exits 0 when `zfs` is missing, no config exists, or no configured dataset exists
  (Live ISO).
- Lock file `/run/ammonite-snapshot.lock` prevents overlapping runs.
- No Perl, no cron: `ammonite-snapshot.timer` runs every 15 minutes.

CLI: `ammonite-snapshot [--config PATH] [--dry-run] [--take] [--prune] [--list] [--status] [--verbose]`
(default action: take + prune).

Not implemented (unused by Ammonite): sanoid script hooks, monitoring/Nagios
modes, syncoid replication.
