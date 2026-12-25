//! ammonite-snapshot - minimal Rust replacement for sanoid's snapshot/prune timer.
//!
//! Manages only snapshots named autosnap_YYYY-MM-DD_HH:MM:SS_<tier> (UTC), exactly
//! like sanoid, so ammonite-time-slider keeps discovering them.

mod config;
mod engine;
mod time;

use config::{build_config, has_dataset_sections, Config, Recursion};
use engine::{autosnap_tier, due_tiers, prune_candidates, snapshot_name, Snap};
use std::collections::BTreeSet;
use std::fs::{File, OpenOptions};
use std::io::Write;
use std::path::Path;
use std::process::Command;
use std::time::{SystemTime, UNIX_EPOCH};

const PRIMARY_CONF: &str = "/etc/ammonite/snapshot.conf";
const LEGACY_CONF: &str = "/etc/sanoid/sanoid.conf";

struct Opts {
    config: Option<String>,
    dry_run: bool,
    take: bool,
    prune: bool,
    list: bool,
    status: bool,
    verbose: bool,
    now: Option<i64>,
}

fn usage() -> &'static str {
    "Usage: ammonite-snapshot [--config PATH] [--dry-run] [--take] [--prune] [--list] [--status] [--verbose]\n\
     With no action flags: take due snapshots, then prune expired autosnap_* snapshots.\n\
       --config PATH  config file (default: /etc/ammonite/snapshot.conf if it lists datasets,\n\
                      otherwise /etc/sanoid/sanoid.conf)\n\
       --dry-run      print the zfs commands that would run; change nothing\n\
       --take         take due snapshots only\n\
       --prune        prune expired autosnap_* snapshots only\n\
       --list         list autosnap_* snapshots of configured datasets\n\
       --status       show configured datasets, retention and newest snapshot per tier\n\
       --now EPOCH    pretend the current time is EPOCH (testing)\n"
}

fn parse_args() -> Result<Opts, String> {
    let mut o = Opts { config: None, dry_run: false, take: false, prune: false, list: false, status: false, verbose: false, now: None };
    let mut it = std::env::args().skip(1);
    while let Some(a) = it.next() {
        match a.as_str() {
            "--config" => o.config = Some(it.next().ok_or("--config needs a path")?),
            s if s.starts_with("--config=") => o.config = Some(s[9..].to_string()),
            "--dry-run" | "-n" => o.dry_run = true,
            "--take" | "--take-snapshots" => o.take = true,
            "--prune" | "--prune-snapshots" => o.prune = true,
            "--list" => o.list = true,
            "--status" => o.status = true,
            "--verbose" | "-v" => o.verbose = true,
            "--now" => o.now = Some(it.next().and_then(|v| v.parse().ok()).ok_or("--now needs an epoch")?),
            "--help" | "-h" => {
                print!("{}", usage());
                std::process::exit(0);
            }
            "--version" | "-V" => {
                println!("ammonite-snapshot {}", env!("CARGO_PKG_VERSION"));
                std::process::exit(0);
            }
            other => return Err(format!("unknown argument: {other}")),
        }
    }
    if !o.take && !o.prune && !o.list && !o.status {
        o.take = true;
        o.prune = true;
    }
    Ok(o)
}

fn which_zfs() -> Option<String> {
    for d in ["/usr/sbin", "/sbin", "/usr/bin", "/bin"] {
        let p = format!("{d}/zfs");
        if Path::new(&p).is_file() {
            return Some(p);
        }
    }
    None
}

fn run_zfs(zfs: &str, args: &[&str]) -> Result<String, String> {
    let out = Command::new(zfs).args(args).output().map_err(|e| format!("{zfs} {}: {e}", args.join(" ")))?;
    if !out.status.success() {
        return Err(format!("zfs {} failed: {}", args.join(" "), String::from_utf8_lossy(&out.stderr).trim()));
    }
    Ok(String::from_utf8_lossy(&out.stdout).into_owned())
}

fn list_datasets(zfs: &str) -> Vec<String> {
    run_zfs(zfs, &["list", "-H", "-o", "name", "-t", "filesystem,volume"])
        .map(|s| s.lines().map(|l| l.trim().to_string()).filter(|l| !l.is_empty()).collect())
        .unwrap_or_default()
}

fn list_snapshots(zfs: &str) -> Result<Vec<Snap>, String> {
    let out = run_zfs(zfs, &["list", "-H", "-p", "-t", "snapshot", "-o", "name,creation"])?;
    let mut v = Vec::new();
    for line in out.lines() {
        let mut f = line.split('\t');
        let (Some(full), Some(cr)) = (f.next(), f.next()) else { continue };
        let Some((ds, name)) = full.split_once('@') else { continue };
        let Ok(creation) = cr.trim().parse::<i64>() else { continue };
        v.push(Snap { dataset: ds.to_string(), name: name.to_string(), creation });
    }
    Ok(v)
}

fn pool_capacity(pool: &str) -> Option<u32> {
    let out = Command::new("zpool").args(["list", "-H", "-p", "-o", "capacity", pool]).output().ok()?;
    String::from_utf8_lossy(&out.stdout).trim().trim_end_matches('%').parse().ok()
}

/// Pick the config file. An explicit --config wins. Otherwise use
/// /etc/ammonite/snapshot.conf when it lists datasets; if it only has templates
/// (the packaged default) fall back to /etc/sanoid/sanoid.conf when present.
fn choose_config(explicit: Option<&str>) -> Option<(String, String)> {
    let read = |p: &str| std::fs::read_to_string(p).ok();
    if let Some(p) = explicit {
        return read(p).map(|t| (p.to_string(), t));
    }
    let primary = read(PRIMARY_CONF);
    if let Some(t) = &primary {
        if has_dataset_sections(t) {
            return Some((PRIMARY_CONF.to_string(), t.clone()));
        }
    }
    if let Some(t) = read(LEGACY_CONF) {
        return Some((LEGACY_CONF.to_string(), t));
    }
    primary.map(|t| (PRIMARY_CONF.to_string(), t))
}

fn lock() -> Option<File> {
    for p in ["/run/ammonite-snapshot.lock", "/tmp/ammonite-snapshot.lock"] {
        if let Ok(f) = OpenOptions::new().create(true).write(true).truncate(false).open(p) {
            return match f.try_lock() {
                Ok(()) => Some(f),
                Err(_) => None,
            };
        }
    }
    None
}

fn main() {
    let o = match parse_args() {
        Ok(o) => o,
        Err(e) => {
            eprintln!("ammonite-snapshot: {e}\n{}", usage());
            std::process::exit(2);
        }
    };
    let now = o.now.unwrap_or_else(|| SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs() as i64).unwrap_or(0));

    let Some(zfs) = which_zfs() else {
        eprintln!("ammonite-snapshot: zfs not found; nothing to do");
        return;
    };
    let Some((conf_path, conf_text)) = choose_config(o.config.as_deref()) else {
        eprintln!("ammonite-snapshot: no config ({PRIMARY_CONF} or {LEGACY_CONF}); nothing to do");
        return;
    };

    let all_ds = list_datasets(&zfs);
    if all_ds.is_empty() && !o.dry_run && !o.list && !o.status {
        eprintln!("ammonite-snapshot: no ZFS datasets visible; nothing to do");
        return;
    }
    let cfg: Config = build_config(&conf_text, |p| {
        let prefix = format!("{p}/");
        all_ds.iter().filter(|d| d.starts_with(&prefix)).cloned().collect()
    });
    for w in &cfg.warnings {
        eprintln!("ammonite-snapshot: warning: {w} ({conf_path})");
    }
    let existing: BTreeSet<&String> = all_ds.iter().collect();
    let datasets: Vec<_> = cfg.datasets.iter().filter(|d| existing.contains(&d.path)).collect();
    for d in cfg.datasets.iter().filter(|d| !existing.contains(&d.path)) {
        eprintln!("ammonite-snapshot: dataset {} not found; skipping", d.path);
    }
    if datasets.is_empty() {
        println!("ammonite-snapshot: no configured datasets exist ({conf_path}); nothing to do");
        return;
    }

    let mutating = (o.take || o.prune) && !o.dry_run;
    let _guard = if mutating {
        match lock() {
            Some(f) => Some(f),
            None => {
                eprintln!("ammonite-snapshot: lock busy or unavailable; exiting");
                return;
            }
        }
    } else {
        None
    };

    let mut snaps = match list_snapshots(&zfs) {
        Ok(s) => s,
        Err(e) => {
            eprintln!("ammonite-snapshot: {e}");
            std::process::exit(1);
        }
    };
    let mut errors = 0;

    if o.list {
        println!("# config: {conf_path}");
        for d in &datasets {
            for s in snaps.iter().filter(|s| s.dataset == d.path && autosnap_tier(&s.name).is_some()) {
                println!("{}\t{}\t{}", s.full(), s.creation, time::format_stamp(s.creation));
            }
        }
    }

    if o.status {
        println!("config: {conf_path}");
        println!("now:    {} UTC ({now})", time::format_stamp(now));
        for d in &datasets {
            let p = &d.policy;
            println!(
                "{}{}: frequently={} hourly={} daily={} weekly={} monthly={} yearly={} autosnap={} autoprune={}{}",
                d.path,
                if d.explicit { "" } else { " (inherited)" },
                p.frequently, p.hourly, p.daily, p.weekly, p.monthly, p.yearly,
                if p.autosnap { "yes" } else { "no" },
                if p.autoprune { "yes" } else { "no" },
                if d.recursion == Recursion::Zfs { " recursive=zfs" } else { "" }
            );
            for tier in config::TIERS {
                let of: Vec<&Snap> = snaps.iter().filter(|s| s.dataset == d.path && autosnap_tier(&s.name) == Some(tier)).collect();
                let newest = of.iter().max_by_key(|s| s.creation);
                println!(
                    "    {:<10} count={:<3} newest={}",
                    tier,
                    of.len(),
                    newest.map(|s| s.name.clone()).unwrap_or_else(|| "-".into())
                );
            }
            let due = due_tiers(p, &snaps, &d.path, now);
            let pr = prune_candidates(p, &snaps, &d.path, now);
            println!("    due now: [{}]  prune now: {}", due.join(","), pr.len());
        }
    }

    if o.take {
        for d in &datasets {
            let due = due_tiers(&d.policy, &snaps, &d.path, now);
            if due.is_empty() {
                if o.verbose {
                    println!("INFO: {}: nothing due", d.path);
                }
                continue;
            }
            let names: Vec<String> = due.iter().map(|t| snapshot_name(now, t)).collect();
            let rec = d.recursion == Recursion::Zfs;
            for n in &names {
                let full = format!("{}@{}", d.path, n);
                if snaps.iter().any(|s| s.full() == full) {
                    continue;
                }
                let mut args: Vec<&str> = vec!["snapshot"];
                if rec {
                    args.push("-r");
                }
                args.push(&full);
                println!("{}taking snapshot {full}{}", if o.dry_run { "[dry-run] " } else { "" }, if rec { " (zfs recursive)" } else { "" });
                if o.dry_run {
                    // pretend it exists so prune planning sees it
                    snaps.push(Snap { dataset: d.path.clone(), name: n.clone(), creation: now });
                    continue;
                }
                match run_zfs(&zfs, &args) {
                    Ok(_) => snaps.push(Snap { dataset: d.path.clone(), name: n.clone(), creation: now }),
                    Err(e) => {
                        eprintln!("ammonite-snapshot: {e}");
                        errors += 1;
                    }
                }
            }
        }
    }

    if o.prune {
        for d in &datasets {
            if d.policy.prune_defer > 0 {
                let pool = d.path.split('/').next().unwrap_or(&d.path);
                if let Some(cap) = pool_capacity(pool) {
                    if cap <= d.policy.prune_defer {
                        println!("INFO: deferring pruning on {} (pool {pool} {cap}% <= prune_defer {})", d.path, d.policy.prune_defer);
                        continue;
                    }
                }
            }
            for s in prune_candidates(&d.policy, &snaps, &d.path, now) {
                // belt and braces: never destroy anything that is not an autosnap_* snapshot
                if autosnap_tier(&s.name).is_none() || s.dataset != d.path {
                    continue;
                }
                let full = s.full();
                println!("{}pruning {full} ...", if o.dry_run { "[dry-run] " } else { "" });
                if o.dry_run {
                    continue;
                }
                if let Err(e) = run_zfs(&zfs, &["destroy", &full]) {
                    eprintln!("ammonite-snapshot: {e}");
                    errors += 1;
                }
            }
        }
    }
    let _ = std::io::stdout().flush();
    if errors > 0 {
        std::process::exit(1);
    }
}
