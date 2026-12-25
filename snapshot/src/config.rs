//! sanoid-compatible INI configuration (/etc/ammonite/snapshot.conf or /etc/sanoid/sanoid.conf).

use std::collections::BTreeMap;

pub const TIERS: [&str; 6] = ["frequently", "hourly", "daily", "weekly", "monthly", "yearly"];

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Recursion {
    None,
    /// recursive = yes: sanoid-style, each child dataset is snapshotted separately.
    Children,
    /// recursive = zfs: one `zfs snapshot -r` on the parent.
    Zfs,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Policy {
    pub frequent_period: u32,
    pub frequently: u32,
    pub hourly: u32,
    pub daily: u32,
    pub weekly: u32,
    pub monthly: u32,
    pub yearly: u32,
    pub autosnap: bool,
    pub autoprune: bool,
    pub hourly_min: u32,
    pub daily_hour: u32,
    pub daily_min: u32,
    pub weekly_wday: u32,
    pub weekly_hour: u32,
    pub weekly_min: u32,
    pub monthly_mday: u32,
    pub monthly_hour: u32,
    pub monthly_min: u32,
    pub yearly_mon: u32,
    pub yearly_mday: u32,
    pub yearly_hour: u32,
    pub yearly_min: u32,
    pub prune_defer: u32,
}

impl Default for Policy {
    /// sanoid.defaults.conf [template_default] values.
    fn default() -> Self {
        Policy {
            frequent_period: 15,
            frequently: 0,
            hourly: 48,
            daily: 90,
            weekly: 0,
            monthly: 6,
            yearly: 0,
            autosnap: true,
            autoprune: true,
            hourly_min: 0,
            daily_hour: 23,
            daily_min: 59,
            weekly_wday: 1,
            weekly_hour: 23,
            weekly_min: 30,
            monthly_mday: 1,
            monthly_hour: 0,
            monthly_min: 0,
            yearly_mon: 1,
            yearly_mday: 1,
            yearly_hour: 0,
            yearly_min: 0,
            prune_defer: 0,
        }
    }
}

impl Policy {
    pub fn retention(&self, tier: &str) -> u32 {
        match tier {
            "frequently" => self.frequently,
            "hourly" => self.hourly,
            "daily" => self.daily,
            "weekly" => self.weekly,
            "monthly" => self.monthly,
            "yearly" => self.yearly,
            _ => 0,
        }
    }
    pub fn period_secs(&self, tier: &str) -> i64 {
        match tier {
            "frequently" => 60 * self.frequent_period.max(1) as i64,
            "hourly" => 3600,
            "daily" => 86400,
            "weekly" => 7 * 86400,
            "monthly" => 31 * 86400,
            "yearly" => (365.25 * 86400.0) as i64,
            _ => 0,
        }
    }
    fn set(&mut self, key: &str, val: &str, warn: &mut Vec<String>, ctx: &str) {
        let n = |v: &str| v.trim().parse::<u32>().ok();
        let b = |v: &str| parse_bool(v);
        let ok = match key {
            "frequent_period" => n(val).filter(|x| *x >= 1).map(|x| self.frequent_period = x).is_some(),
            "frequently" => n(val).map(|x| self.frequently = x).is_some(),
            "hourly" => n(val).map(|x| self.hourly = x).is_some(),
            "daily" => n(val).map(|x| self.daily = x).is_some(),
            "weekly" => n(val).map(|x| self.weekly = x).is_some(),
            "monthly" => n(val).map(|x| self.monthly = x).is_some(),
            "yearly" => n(val).map(|x| self.yearly = x).is_some(),
            "autosnap" => b(val).map(|x| self.autosnap = x).is_some(),
            "autoprune" => b(val).map(|x| self.autoprune = x).is_some(),
            "hourly_min" => n(val).map(|x| self.hourly_min = x).is_some(),
            "daily_hour" => n(val).map(|x| self.daily_hour = x).is_some(),
            "daily_min" => n(val).map(|x| self.daily_min = x).is_some(),
            "weekly_wday" => n(val).filter(|x| *x <= 6).map(|x| self.weekly_wday = x).is_some(),
            "weekly_hour" => n(val).map(|x| self.weekly_hour = x).is_some(),
            "weekly_min" => n(val).map(|x| self.weekly_min = x).is_some(),
            "monthly_mday" => n(val).map(|x| self.monthly_mday = x).is_some(),
            "monthly_hour" => n(val).map(|x| self.monthly_hour = x).is_some(),
            "monthly_min" => n(val).map(|x| self.monthly_min = x).is_some(),
            "yearly_mon" => n(val).map(|x| self.yearly_mon = x).is_some(),
            "yearly_mday" => n(val).map(|x| self.yearly_mday = x).is_some(),
            "yearly_hour" => n(val).map(|x| self.yearly_hour = x).is_some(),
            "yearly_min" => n(val).map(|x| self.yearly_min = x).is_some(),
            "prune_defer" => n(val).map(|x| self.prune_defer = x).is_some(),
            _ => return,
        };
        if !ok {
            warn.push(format!("ignoring invalid value {key} = {val} in [{ctx}]"));
        }
    }
}

pub fn parse_bool(v: &str) -> Option<bool> {
    match v.trim().to_ascii_lowercase().as_str() {
        "1" | "true" | "yes" | "on" => Some(true),
        "0" | "false" | "no" | "off" | "" => Some(false),
        _ => None,
    }
}

#[derive(Debug, Clone, Default)]
struct Section {
    kv: BTreeMap<String, String>,
}

#[derive(Debug, Clone)]
pub struct DatasetCfg {
    pub section: String,
    pub path: String,
    pub policy: Policy,
    pub recursion: Recursion,
    pub process_children_only: bool,
    pub skip_children: bool,
    pub explicit: bool,
}

#[derive(Debug, Clone, Default)]
pub struct Config {
    pub datasets: Vec<DatasetCfg>,
    pub warnings: Vec<String>,
}

/// Parse INI text into ordered sections.
fn parse_ini(text: &str, warnings: &mut Vec<String>) -> Vec<(String, Section)> {
    let mut out: Vec<(String, Section)> = Vec::new();
    for (lineno, raw) in text.lines().enumerate() {
        let line = raw.trim();
        if line.is_empty() || line.starts_with('#') || line.starts_with(';') {
            continue;
        }
        if line.starts_with('[') {
            match line.find(']') {
                Some(end) => {
                    let name = line[1..end].trim().to_string();
                    if !out.iter().any(|(n, _)| *n == name) {
                        out.push((name, Section::default()));
                    }
                }
                None => warnings.push(format!("line {}: malformed section header", lineno + 1)),
            }
            continue;
        }
        let Some((k, v)) = line.split_once('=') else {
            warnings.push(format!("line {}: ignored (no '=')", lineno + 1));
            continue;
        };
        let Some((_, sec)) = out.last_mut() else {
            warnings.push(format!("line {}: key outside any section", lineno + 1));
            continue;
        };
        let key = k.trim().to_ascii_lowercase();
        let mut val = v.trim().to_string();
        // strip trailing inline comment preceded by whitespace
        if let Some(i) = val.find(" #") {
            val.truncate(i);
            val = val.trim().to_string();
        }
        sec.kv.entry(key).or_insert(val); // first occurrence wins, like sanoid
    }
    out
}

fn is_template(name: &str) -> bool {
    name.starts_with("template_")
}

fn recursion_of(v: Option<&String>) -> Recursion {
    match v {
        Some(s) if s.trim().eq_ignore_ascii_case("zfs") => Recursion::Zfs,
        Some(s) if parse_bool(s) == Some(true) => Recursion::Children,
        _ => Recursion::None,
    }
}

/// Build the effective configuration. `children_of(path)` returns all descendant datasets.
pub fn build_config<F: Fn(&str) -> Vec<String>>(text: &str, children_of: F) -> Config {
    let mut warnings = Vec::new();
    let sections = parse_ini(text, &mut warnings);
    let get = |name: &str| sections.iter().find(|(n, _)| n == name).map(|(_, s)| s);

    let mut base = Policy::default();
    if let Some(td) = get("template_default") {
        for (k, v) in &td.kv {
            base.set(k, v, &mut warnings, "template_default");
        }
    }

    // explicit dataset sections, in file order
    let mut explicit: Vec<DatasetCfg> = Vec::new();
    for (name, sec) in &sections {
        if is_template(name) || name == "version" {
            continue;
        }
        let mut policy = base.clone();
        if let Some(ut) = sec.kv.get("use_template") {
            for t in ut.split(',') {
                let t = t.trim();
                if t.is_empty() || t == "default" {
                    continue;
                }
                let tname = format!("template_{t}");
                match get(&tname) {
                    Some(ts) => {
                        for (k, v) in &ts.kv {
                            if k == "use_template" || k == "recursive" {
                                continue;
                            }
                            policy.set(k, v, &mut warnings, &tname);
                        }
                    }
                    None => warnings.push(format!("[{name}]: template '{t}' not found")),
                }
            }
        }
        for (k, v) in &sec.kv {
            if k == "use_template" || k == "recursive" || k == "skip_children" {
                continue;
            }
            policy.set(k, v, &mut warnings, name);
        }
        let path = sec.kv.get("path").map(|p| p.trim().to_string()).filter(|p| !p.is_empty()).unwrap_or_else(|| name.clone());
        explicit.push(DatasetCfg {
            section: name.clone(),
            path,
            policy,
            recursion: recursion_of(sec.kv.get("recursive")),
            process_children_only: sec.kv.get("process_children_only").and_then(|v| parse_bool(v)).unwrap_or(false),
            skip_children: sec.kv.get("skip_children").and_then(|v| parse_bool(v)).unwrap_or(false),
            explicit: true,
        });
    }

    // recursive expansion (sanoid semantics)
    let mut result: Vec<DatasetCfg> = explicit.clone();
    for parent in &explicit {
        if parent.recursion == Recursion::None && !parent.skip_children {
            continue;
        }
        for child in children_of(&parent.path) {
            if child == parent.path {
                continue;
            }
            if parent.skip_children {
                result.retain(|d| !(d.path == child && !d.explicit));
                continue;
            }
            if explicit.iter().any(|d| d.path == child) {
                continue; // explicitly configured children keep their own settings
            }
            let mut c = parent.clone();
            c.section = child.clone();
            c.path = child.clone();
            c.recursion = Recursion::None;
            c.skip_children = false;
            c.process_children_only = false;
            c.explicit = false;
            if parent.recursion == Recursion::Zfs {
                c.policy.autosnap = false; // covered by the parent's zfs -r snapshot
            }
            match result.iter_mut().find(|d| d.path == child) {
                Some(existing) => *existing = c,
                None => result.push(c),
            }
        }
    }
    result.retain(|d| !d.process_children_only);
    Config { datasets: result, warnings }
}

/// True if the config text declares at least one dataset (non-template) section.
pub fn has_dataset_sections(text: &str) -> bool {
    let mut w = Vec::new();
    parse_ini(text, &mut w).iter().any(|(n, _)| !is_template(n) && n != "version")
}
