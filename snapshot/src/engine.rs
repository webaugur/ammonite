//! Snapshot naming, due checks and retention pruning (sanoid-compatible, UTC).

use crate::config::{Policy, TIERS};
use crate::time::{civil_from_epoch, days_in_month, epoch_from_civil, format_stamp, parse_stamp};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Snap {
    pub dataset: String,
    pub name: String,
    pub creation: i64,
}

impl Snap {
    pub fn full(&self) -> String {
        format!("{}@{}", self.dataset, self.name)
    }
}

/// Tier of an autosnap snapshot, or None for anything not named
/// `autosnap_<stamp>_<tier>` (manual, beadm-*, nanny-*, zbm-*, zboot snapshots...).
pub fn autosnap_tier(name: &str) -> Option<&'static str> {
    let rest = name.strip_prefix("autosnap_")?;
    if rest.len() < 21 || rest.as_bytes()[19] != b'_' {
        return None;
    }
    parse_stamp(&rest[..19])?;
    let tier = &rest[20..];
    TIERS.iter().copied().find(|t| *t == tier)
}

pub fn snapshot_name(now: i64, tier: &str) -> String {
    format!("autosnap_{}_{}", format_stamp(now), tier)
}

fn prev_month(y: i64, m: u32) -> (i64, u32) {
    if m == 1 { (y - 1, 12) } else { (y, m - 1) }
}

/// Most recent preferred time (<= now) for a tier, in UTC.
pub fn last_preferred(p: &Policy, tier: &str, now: i64) -> i64 {
    let c = civil_from_epoch(now);
    match tier {
        "frequently" => {
            let per = p.frequent_period.max(1);
            let slot = (c.min / per) * per;
            epoch_from_civil(c.year, c.mon, c.day, c.hour, slot, 0)
        }
        "hourly" => {
            let mut t = epoch_from_civil(c.year, c.mon, c.day, c.hour, p.hourly_min.min(59), 0);
            if t > now {
                t -= 3600;
            }
            t
        }
        "daily" => {
            let mut t = epoch_from_civil(c.year, c.mon, c.day, p.daily_hour.min(23), p.daily_min.min(59), 0);
            if t > now {
                t -= 86400;
            }
            t
        }
        "weekly" => {
            let base = epoch_from_civil(c.year, c.mon, c.day, p.weekly_hour.min(23), p.weekly_min.min(59), 0);
            let mut back = (c.wday + 7 - p.weekly_wday.min(6)) % 7;
            let mut t = base - back as i64 * 86400;
            if t > now {
                back += 7;
                t = base - back as i64 * 86400;
            }
            t
        }
        "monthly" => {
            let d = p.monthly_mday.clamp(1, days_in_month(c.year, c.mon));
            let mut t = epoch_from_civil(c.year, c.mon, d, p.monthly_hour.min(23), p.monthly_min.min(59), 0);
            if t > now {
                let (py, pm) = prev_month(c.year, c.mon);
                let pd = p.monthly_mday.clamp(1, days_in_month(py, pm));
                t = epoch_from_civil(py, pm, pd, p.monthly_hour.min(23), p.monthly_min.min(59), 0);
            }
            t
        }
        "yearly" => {
            let mon = p.yearly_mon.clamp(1, 12);
            let d = p.yearly_mday.clamp(1, days_in_month(c.year, mon));
            let mut t = epoch_from_civil(c.year, mon, d, p.yearly_hour.min(23), p.yearly_min.min(59), 0);
            if t > now {
                let pd = p.yearly_mday.clamp(1, days_in_month(c.year - 1, mon));
                t = epoch_from_civil(c.year - 1, mon, pd, p.yearly_hour.min(23), p.yearly_min.min(59), 0);
            }
            t
        }
        _ => now,
    }
}

/// Tiers due for a new snapshot on this dataset (sanoid rule: newest snapshot of the
/// tier is older than the most recent preferred time; tiers with retention 0 are off).
pub fn due_tiers(p: &Policy, snaps: &[Snap], dataset: &str, now: i64) -> Vec<&'static str> {
    let mut due = Vec::new();
    if !p.autosnap {
        return due;
    }
    for tier in TIERS {
        if p.retention(tier) == 0 {
            continue;
        }
        let newest = snaps
            .iter()
            .filter(|s| s.dataset == dataset && autosnap_tier(&s.name) == Some(tier))
            .map(|s| s.creation)
            .max();
        let preferred = last_preferred(p, tier, now);
        let is_due = match newest {
            Some(c) => c < preferred,
            None => true,
        };
        if is_due {
            due.push(tier);
        }
    }
    due
}

/// Snapshots to prune on one dataset. Only autosnap_* snapshots of a known tier are
/// ever returned. sanoid rule: prune a snapshot if it is older than retention*period
/// AND more than `retention` snapshots of that tier exist (retention 0 => prune all).
pub fn prune_candidates(p: &Policy, snaps: &[Snap], dataset: &str, now: i64) -> Vec<Snap> {
    let mut out = Vec::new();
    if !p.autoprune {
        return out;
    }
    for tier in TIERS {
        let mut of_tier: Vec<&Snap> = snaps
            .iter()
            .filter(|s| s.dataset == dataset && autosnap_tier(&s.name) == Some(tier))
            .collect();
        of_tier.sort_by(|a, b| a.creation.cmp(&b.creation).then(a.name.cmp(&b.name)));
        let keep = p.retention(tier) as usize;
        let max_age_cutoff = now - p.retention(tier) as i64 * p.period_secs(tier);
        let mut count = of_tier.len();
        for s in of_tier {
            if s.creation < max_age_cutoff && count > keep {
                out.push(s.clone());
                count -= 1;
            }
        }
    }
    out
}
