# ammonite-priority

Systemd cgroup v2 priority tiering for Ammonite OS (`webaugur/ammonite#37`).

## What it configures

1. **System-level cgroup v2 delegation (`user@.service` & `user-.slice`):**
   - Enables `CPUAccounting=yes` and `IOAccounting=yes` on `user-.slice` and `user@.service`.
   - Expands `user@.service` delegation from `pids memory cpu` to `Delegate=cpu cpuset io memory pids`.
   - Without `io` delegation, `IOWeight=` on user slices and scopes (including `background.slice` and `run-build -p IOWeight=10`) is silently ignored. Without `cpuset` delegation, opt-in `AllowedCPUs=` policies cannot be applied to user slices.

2. **User slice hierarchy (`CPUWeight` / `IOWeight` / `MemoryLow`):**

   | Tier | Unit | CPUWeight | IOWeight | MemoryLow | Role |
   |---|---|---:|---:|---:|---|
   | Tier 1 | `session.slice` | 500 | 500 | 512M | GNOME Shell compositor, input, PipeWire/WirePlumber audio, core session daemons |
   | Tier 1 | `org.gnome.Shell@.service` | 500 | 500 | 256M | Reinforces compositor inside `session.slice` (covers `@ubuntu`, `@wayland`, etc.) |
   | Tier 1 | `ammonite-menubar-daemon.service`, `ammonite-soundd.service` | (inherits `session.slice`) | (inherits `session.slice`) | — | Moved from `app.slice` into `session.slice` |
   | Tier 2 | `ammonite-io.slice` | 100 | 250 | — | Interactive storage/file-op slice prioritized behind GUI and ahead of general apps/background |
   | Normal | `app.slice` | 100 | 100 | — | Regular interactive user applications (`app-*.scope`) |
   | Batch | `background.slice` | 20 | 20 | — | Background/batch tasks, indexers, `ammonite-dump` captures |
   | Build | `run-build` scopes | 10 | 10 | — | Compile/test jobs (now actually enforced for I/O too) |

3. **Why cgroup v2 weights instead of negative `Nice=` on `org.gnome.Shell@.service`:**
   - `CPUWeight` and `IOWeight` are per-cgroup properties: when GNOME Shell launches an app into an `app.slice/app-*.scope`, the app immediately receives `app.slice` weights (`100`), never `session.slice` (`500`).
   - Process `nice` and `ioprio` are inherited across `fork()`/`exec()`. Setting `Nice=-5` on `gnome-shell` would leak `Nice=-5` to every child app forked by the shell, defeating Tier 1 vs `app.slice` isolation.
   - Mutter's KMS thread (`NI=-15`) and PipeWire/WirePlumber (`NI=-11`) continue to use `rtkit-daemon` as designed.
   - Root/system recovery services (`sshd`, TTY `getty`, `systemd-journald`, kernel threads) remain in `system.slice` and are never starved.

## Block schedulers & ZFS notes

- On rotating SATA/SAS disks (e.g. Tower5810's `sdb`–`sde`), Linux defaults to `bfq`, which directly honors cgroup v2 `IOWeight` (`io.bfq.weight`).
- On NVMe and fast SATA SSDs (`none` / `mq-deadline`), forcing `bfq` is intentionally avoided to prevent lock contention and throughput regressions.
- ZFS submits vdev I/O from kernel threads in the root cgroup and already enforces its own internal queue priorities (`zfs_vdev_sync_read_min_active=10`, `zfs_vdev_sync_write_min_active=10` ahead of `async_read=1..3`, `async_write=2..10`, and `scrub=1..3`). No ZFS module overrides are forced by this package.

## Opt-in Dedicated Desktop Cores (`AllowedCPUs=`)

Because `ammonite-priority` delegates `cpuset` to `user@.service`, machines with plenty of cores can optionally reserve an SMT pair for `session.slice` and keep `background.slice` off those cores. This is kept opt-in so 2–4 core VMs and Live ISOs are never starved and peak multi-core build throughput is not reduced unless desired.

Example for an 8-core / 16-thread CPU with SMT pair `(0,8)` (such as Tower5810's Xeon E5-1660 v3):

```bash
mkdir -p ~/.config/systemd/user/session.slice.d ~/.config/systemd/user/background.slice.d
printf '[Slice]\nAllowedCPUs=0,8\n' > ~/.config/systemd/user/session.slice.d/90-dedicated-cores.conf
printf '[Slice]\nAllowedCPUs=1-7,9-15\n' > ~/.config/systemd/user/background.slice.d/90-dedicated-cores.conf
systemctl --user daemon-reload
```

To revert, remove those two files and run `systemctl --user daemon-reload`.
