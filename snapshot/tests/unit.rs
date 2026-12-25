use ammonite_snapshot::config::{build_config, has_dataset_sections, Recursion};
use ammonite_snapshot::engine::{autosnap_tier, due_tiers, last_preferred, prune_candidates, snapshot_name, Snap};
use ammonite_snapshot::time::{civil_from_epoch, format_stamp, parse_stamp};

const TOWER: &str = r#"
# comment
[rpool/USERDATA/home_ulmkkv]
	use_template = timeslider
	recursive = no

[Library/Documents/user]
	use_template = timeslider
	recursive = no

[Library]
	use_template = daily
	recursive = no

[template_timeslider]
	frequent_period = 15
	frequently = 4
	hourly = 24
	daily = 14
	weekly = 4
	monthly = 6
	yearly = 0
	autosnap = yes
	autoprune = yes

[template_daily]
	frequently = 0
	hourly = 0
	daily = 7
	weekly = 4
	monthly = 3
	yearly = 0
	autosnap = yes
	autoprune = yes
"#;

fn none(_: &str) -> Vec<String> { vec![] }

fn snap(ds: &str, name: &str, creation: i64) -> Snap {
    Snap { dataset: ds.into(), name: name.into(), creation }
}

#[test]
fn parses_tower_config_templates() {
    let c = build_config(TOWER, none);
    assert_eq!(c.datasets.len(), 3);
    let home = c.datasets.iter().find(|d| d.path == "rpool/USERDATA/home_ulmkkv").unwrap();
    assert_eq!(home.policy.frequently, 4);
    assert_eq!(home.policy.hourly, 24);
    assert_eq!(home.policy.daily, 14);
    assert_eq!(home.policy.weekly, 4);
    assert_eq!(home.policy.monthly, 6);
    assert_eq!(home.policy.yearly, 0);
    assert_eq!(home.policy.frequent_period, 15);
    assert_eq!(home.recursion, Recursion::None);
    let lib = c.datasets.iter().find(|d| d.path == "Library").unwrap();
    assert_eq!(lib.policy.hourly, 0);
    assert_eq!(lib.policy.daily, 7);
    assert_eq!(lib.policy.monthly, 3);
    assert!(lib.policy.autosnap && lib.policy.autoprune);
    // sanoid defaults still apply for unspecified keys
    assert_eq!(lib.policy.daily_hour, 23);
    assert_eq!(lib.policy.daily_min, 59);
}

#[test]
fn templates_only_config_has_no_datasets() {
    assert!(!has_dataset_sections("[template_timeslider]\n\tfrequently = 4\n"));
    assert!(has_dataset_sections(TOWER));
}

#[test]
fn recursive_and_process_children_only() {
    let text = "[tank/a]\n\tuse_template = t\n\trecursive = yes\n\n[tank/b]\n\trecursive = zfs\n\tprocess_children_only = yes\n\n[tank/a/keep]\n\tdaily = 2\n\n[template_t]\n\thourly = 5\n";
    let kids = |p: &str| -> Vec<String> {
        match p {
            "tank/a" => vec!["tank/a/x".into(), "tank/a/keep".into(), "tank/a/x/y".into()],
            "tank/b" => vec!["tank/b/c".into()],
            _ => vec![],
        }
    };
    let c = build_config(text, kids);
    let paths: Vec<&str> = c.datasets.iter().map(|d| d.path.as_str()).collect();
    assert!(paths.contains(&"tank/a"));
    assert!(paths.contains(&"tank/a/x"));
    assert!(paths.contains(&"tank/a/x/y"));
    let keep = c.datasets.iter().find(|d| d.path == "tank/a/keep").unwrap();
    assert_eq!(keep.policy.daily, 2);
    assert!(keep.explicit);
    let x = c.datasets.iter().find(|d| d.path == "tank/a/x").unwrap();
    assert_eq!(x.policy.hourly, 5);
    assert!(!x.explicit);
    // process_children_only drops the parent itself; recursive=zfs children are not snapshotted separately
    assert!(!paths.contains(&"tank/b"));
    let bc = c.datasets.iter().find(|d| d.path == "tank/b/c").unwrap();
    assert!(!bc.policy.autosnap);
}

#[test]
fn timestamp_roundtrip_utc() {
    // 2026-12-25 13:00:03 UTC == the name sanoid wrote at 08:00:03 EST
    let t = parse_stamp("2026-12-25_13:00:03").unwrap();
    assert_eq!(format_stamp(t), "2026-12-25_13:00:03");
    let c = civil_from_epoch(t);
    assert_eq!((c.year, c.mon, c.day, c.hour, c.min, c.sec), (2026, 12, 25, 13, 0, 3));
    assert_eq!(c.wday, 5); // Friday
    assert_eq!(parse_stamp("1970-01-01_00:00:00"), Some(0));
    assert!(parse_stamp("2026-13-01_00:00:00").is_none());
    assert!(parse_stamp("2026-02-30_00:00:00").is_none());
    assert_eq!(snapshot_name(t, "hourly"), "autosnap_2026-12-25_13:00:03_hourly");
}

#[test]
fn only_autosnap_names_are_managed() {
    assert_eq!(autosnap_tier("autosnap_2026-12-25_13:00:03_hourly"), Some("hourly"));
    assert_eq!(autosnap_tier("autosnap_2026-12-25_12:15:01_frequently"), Some("frequently"));
    for n in [
        "beadm-apt-20261225-074802",
        "nanny-weekly-2026-12-12",
        "zbm-daily-20261225T105939Z",
        "refactor-2026-10-25",
        "autosnap_2026-12-25_13:00:03_custom",
        "autosnap_manual",
        "install",
        "ammonite-zboot-20261225",
    ] {
        assert_eq!(autosnap_tier(n), None, "{n}");
    }
}

#[test]
fn due_checks_follow_sanoid() {
    let c = build_config(TOWER, none);
    let home = &c.datasets.iter().find(|d| d.path == "rpool/USERDATA/home_ulmkkv").unwrap().policy;
    let now = parse_stamp("2026-12-25_13:05:00").unwrap();
    // frequent slot 13:00, hourly 13:00
    let snaps = vec![
        snap("home", "autosnap_2026-12-25_13:00:03_hourly", parse_stamp("2026-12-25_13:00:03").unwrap()),
        snap("home", "autosnap_2026-12-25_12:45:35_frequently", parse_stamp("2026-12-25_12:45:35").unwrap()),
    ];
    let due = due_tiers(home, &snaps, "home", now);
    assert!(!due.contains(&"hourly"));
    assert!(due.contains(&"frequently"));
    assert!(!due.contains(&"yearly")); // yearly = 0 -> never
    // daily preferred is 23:59 previous day
    assert_eq!(last_preferred(home, "daily", now), parse_stamp("2026-12-24_23:59:00").unwrap());
    // weekly: Monday 23:30; 2026-12-25 is Friday -> Monday 2026-12-21
    assert_eq!(last_preferred(home, "weekly", now), parse_stamp("2026-12-21_23:30:00").unwrap());
    assert_eq!(last_preferred(home, "monthly", now), parse_stamp("2026-12-01_00:00:00").unwrap());
    assert_eq!(last_preferred(home, "frequently", parse_stamp("2026-12-25_13:14:59").unwrap()), parse_stamp("2026-12-25_13:00:00").unwrap());
}

#[test]
fn pruning_respects_retention_and_never_touches_other_snapshots() {
    let c = build_config(TOWER, none);
    let home = &c.datasets.iter().find(|d| d.path == "rpool/USERDATA/home_ulmkkv").unwrap().policy;
    let now = parse_stamp("2026-12-25_13:00:00").unwrap();
    let mut snaps = Vec::new();
    // 30 hourly snapshots, one per hour back from now -> hourly=24 keeps those within 24h plus... rule:
    // prune if older than 24h and count > 24.
    for i in 0..30 {
        let t = now - i * 3600;
        snaps.push(snap("home", &snapshot_name(t, "hourly"), t));
    }
    // protected snapshots, all very old
    for n in ["beadm-apt-20260101-000000", "nanny-weekly-2026-01-01", "refactor-2026-10-25", "manual_hourly", "zbm-daily-20260101T000000Z"] {
        snaps.push(snap("home", n, now - 300 * 86400));
    }
    // other dataset's old autosnaps must not be pruned via this dataset
    snaps.push(snap("other", &snapshot_name(now - 100 * 86400, "hourly"), now - 100 * 86400));
    let pr = prune_candidates(home, &snaps, "home", now);
    assert!(pr.iter().all(|s| s.dataset == "home" && autosnap_tier(&s.name).is_some()));
    // hourly older than 24h: i = 25..29 -> 5 candidates, count 30 > 24
    assert_eq!(pr.len(), 5, "{:?}", pr.iter().map(|s| s.name.clone()).collect::<Vec<_>>());
    for s in &pr {
        assert!(s.creation < now - 24 * 3600);
    }
}

#[test]
fn pruning_keeps_minimum_count_and_zero_retention_prunes_all() {
    let c = build_config(TOWER, none);
    let lib = &c.datasets.iter().find(|d| d.path == "Library").unwrap().policy;
    let now = parse_stamp("2026-12-25_13:00:00").unwrap();
    // 3 dailies, all older than 7 days: daily=7 means keep at least 7 -> nothing pruned
    let snaps: Vec<Snap> = (0..3).map(|i| { let t = now - (30 + i) * 86400; snap("Library", &snapshot_name(t, "daily"), t) }).collect();
    assert!(prune_candidates(lib, &snaps, "Library", now).is_empty());
    // Library hourly = 0 -> all hourly autosnaps pruned
    let hs: Vec<Snap> = (0..3).map(|i| { let t = now - (i + 1) * 3600; snap("Library", &snapshot_name(t, "hourly"), t) }).collect();
    assert_eq!(prune_candidates(lib, &hs, "Library", now).len(), 3);
}
