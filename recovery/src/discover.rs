use std::collections::BTreeMap;
use std::fs;
use std::path::Path;
use std::process::Command;
use std::time::{SystemTime, UNIX_EPOCH};

use serde::Deserialize;

use crate::model::{
    ContainerKind, DiscoveryReport, EfiBootEntry, KernelImage, KernelSource, LinuxRoot,
    ZfsBootEnv, ZfsPool, ZfsSnapshot, format_epoch_utc,
};

#[derive(Debug, Deserialize)]
struct LsblkOutput {
    #[serde(default)]
    blockdevices: Vec<LsblkDev>,
}

#[derive(Debug, Deserialize)]
struct LsblkDev {
    #[serde(default)]
    name: Option<String>,
    #[serde(default)]
    path: Option<String>,
    #[serde(default)]
    fstype: Option<String>,
    #[serde(default)]
    uuid: Option<String>,
    #[serde(default)]
    label: Option<String>,
    #[serde(default)]
    size: Option<String>,
    #[serde(default, rename = "type")]
    dev_type: Option<String>,
    #[serde(default)]
    mountpoint: Option<String>,
    #[serde(default)]
    pkname: Option<String>,
    #[serde(default)]
    partlabel: Option<String>,
    #[serde(default)]
    children: Vec<LsblkDev>,
}

pub fn parse_lsblk_json(json_str: &str) -> Result<Vec<LinuxRoot>, String> {
    let parsed: LsblkOutput =
        serde_json::from_str(json_str).map_err(|e| format!("Failed to parse lsblk JSON: {}", e))?;
    let mut roots = Vec::new();
    for dev in &parsed.blockdevices {
        collect_lsblk_dev(dev, None, &mut roots);
    }
    Ok(roots)
}

fn collect_lsblk_dev(dev: &LsblkDev, parent_path: Option<&str>, out: &mut Vec<LinuxRoot>) {
    let path = dev.path.clone().unwrap_or_else(|| {
        format!("/dev/{}", dev.name.as_deref().unwrap_or("unknown"))
    });
    let dev_type = dev.dev_type.as_deref().unwrap_or("");
    let fstype = dev.fstype.as_deref().unwrap_or("");

    let is_interesting_fs = matches!(
        fstype,
        "ext4" | "ext3" | "btrfs" | "xfs" | "f2fs" | "crypto_LUKS" | "linux_raid_member"
    );
    let is_lvm_lv = dev_type == "lvm";
    let is_md_array = dev_type.starts_with("raid");

    if is_interesting_fs && dev_type != "loop" {
        let container = if fstype == "crypto_LUKS" {
            ContainerKind::Luks
        } else if is_lvm_lv {
            ContainerKind::Lvm
        } else if is_md_array || fstype == "linux_raid_member" {
            ContainerKind::MdRaid
        } else {
            ContainerKind::Direct
        };

        let label = dev
            .label
            .as_deref()
            .filter(|s| !s.trim().is_empty())
            .or_else(|| dev.partlabel.as_deref().filter(|s| !s.trim().is_empty()))
            .or(dev.name.as_deref())
            .unwrap_or("Linux Volume")
            .to_string();

        let backing = dev
            .pkname
            .as_deref()
            .map(|p| format!("/dev/{}", p))
            .or_else(|| parent_path.map(str::to_string));

        let mut notes = Vec::new();
        if fstype == "crypto_LUKS" {
            notes.push("Encrypted LUKS container — unlock required before mounting".to_string());
        } else if fstype == "linux_raid_member" {
            notes.push("mdraid member — assemble array or select /dev/md* device".to_string());
        }
        if let Some(mp) = dev.mountpoint.as_deref().filter(|s| !s.is_empty()) {
            notes.push(format!("Currently mounted at {}", mp));
        }

        let kernel = dev
            .mountpoint
            .as_deref()
            .and_then(probe_mounted_boot_kernel);
        let needs_fallback = kernel.is_none();

        out.push(LinuxRoot {
            id: format!("linux:{}", path),
            label,
            device: path.clone(),
            fstype: fstype.to_string(),
            uuid: dev.uuid.clone().filter(|u| !u.is_empty()),
            size: dev.size.clone().unwrap_or_else(|| "?".to_string()),
            mountpoint: dev.mountpoint.clone().filter(|m| !m.is_empty()),
            container,
            backing_device: backing,
            kernel,
            needs_live_kernel_fallback: needs_fallback,
            notes,
        });
    }

    for child in &dev.children {
        collect_lsblk_dev(child, Some(&path), out);
    }
}

pub fn parse_zpool_list(text: &str) -> Vec<ZfsPool> {
    let mut pools = Vec::new();
    for line in text.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let cols: Vec<&str> = trimmed.split('\t').collect();
        if cols.len() < 5 {
            continue;
        }
        let altroot = cols
            .get(5)
            .copied()
            .filter(|s| !s.is_empty() && *s != "-");
        pools.push(ZfsPool {
            name: cols[0].to_string(),
            health: cols[1].to_string(),
            size: cols[2].to_string(),
            alloc: cols[3].to_string(),
            free: cols[4].to_string(),
            imported: true,
            altroot: altroot.map(str::to_string),
        });
    }
    pools
}

pub fn parse_zpool_import_probe(text: &str) -> Vec<ZfsPool> {
    let mut pools = Vec::new();
    let mut cur_name: Option<String> = None;
    let mut cur_state: Option<String> = None;

    for line in text.lines() {
        let trimmed = line.trim();
        if let Some(rest) = trimmed.strip_prefix("pool:") {
            if let Some(name) = cur_name.take() {
                pools.push(ZfsPool {
                    name,
                    health: cur_state.take().unwrap_or_else(|| "UNIMPORTED".to_string()),
                    size: "-".to_string(),
                    alloc: "-".to_string(),
                    free: "-".to_string(),
                    imported: false,
                    altroot: None,
                });
            }
            cur_name = Some(rest.trim().to_string());
        } else if let Some(rest) = trimmed.strip_prefix("state:") {
            cur_state = Some(rest.trim().to_string());
        }
    }
    if let Some(name) = cur_name {
        pools.push(ZfsPool {
            name,
            health: cur_state.unwrap_or_else(|| "UNIMPORTED".to_string()),
            size: "-".to_string(),
            alloc: "-".to_string(),
            free: "-".to_string(),
            imported: false,
            altroot: None,
        });
    }
    pools
}

/// Parses output of:
/// zfs list -H -p -o name,type,used,refer,mountpoint,canmount,creation,org.zfsbootmenu:commandline,org.zfsbootmenu:rootprefix,org.zfsbootmenu:active -t filesystem,snapshot
pub fn parse_zfs_list(text: &str) -> Vec<ZfsBootEnv> {
    let mut be_map: BTreeMap<String, ZfsBootEnv> = BTreeMap::new();
    let mut snapshots: Vec<ZfsSnapshot> = Vec::new();

    for line in text.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let cols: Vec<&str> = trimmed.split('\t').collect();
        if cols.len() < 7 {
            continue;
        }
        let name = cols[0];
        let kind = cols[1];
        let used: u64 = cols[2].parse().unwrap_or(0);
        let refer: u64 = cols[3].parse().unwrap_or(0);
        let mountpoint = cols[4];
        let canmount = cols[5];
        let creation: u64 = cols[6].parse().unwrap_or(0);
        let cmdline = cols.get(7).copied().filter(|s| !s.is_empty() && *s != "-");
        let rootprefix = cols.get(8).copied().filter(|s| !s.is_empty() && *s != "-");
        let active_prop = cols.get(9).copied().unwrap_or("-");

        if kind == "snapshot" {
            if let Some((ds, snap)) = name.split_once('@') {
                snapshots.push(ZfsSnapshot {
                    full_name: name.to_string(),
                    dataset: ds.to_string(),
                    snap_name: snap.to_string(),
                    used,
                    refer,
                    creation_epoch: creation,
                    creation_human: format_epoch_utc(creation),
                });
            }
            continue;
        }

        if kind == "filesystem" {
            // Identify root/boot-environment datasets: mountpoint == "/" or "/ROOT/" in path
            let is_be = mountpoint == "/"
                || name.contains("/ROOT/")
                || active_prop == "on";
            if !is_be {
                continue;
            }
            let pool = name.split('/').next().unwrap_or(name).to_string();
            let short_name = name.rsplit('/').next().unwrap_or(name).to_string();
            let active = active_prop == "on" || (mountpoint == "/" && canmount == "on");

            let kernel = if mountpoint == "/" {
                probe_mounted_boot_kernel("/")
            } else {
                None
            };

            be_map.insert(
                name.to_string(),
                ZfsBootEnv {
                    dataset: name.to_string(),
                    pool,
                    name: short_name,
                    mountpoint: mountpoint.to_string(),
                    canmount: canmount.to_string(),
                    used,
                    refer,
                    active,
                    commandline: cmdline.map(str::to_string),
                    rootprefix: rootprefix.map(str::to_string),
                    kernel,
                    snapshots: Vec::new(),
                },
            );
        }
    }

    for snap in snapshots {
        if let Some(be) = be_map.get_mut(&snap.dataset) {
            be.snapshots.push(snap);
        }
    }

    let mut result: Vec<ZfsBootEnv> = be_map.into_values().collect();
    for be in &mut result {
        be.snapshots
            .sort_by(|a, b| b.creation_epoch.cmp(&a.creation_epoch));
    }
    result.sort_by(|a, b| b.active.cmp(&a.active).then_with(|| a.dataset.cmp(&b.dataset)));
    result
}

pub fn parse_efibootmgr(text: &str) -> Vec<EfiBootEntry> {
    let mut entries = Vec::new();
    for line in text.lines() {
        let trimmed = line.trim();
        if !trimmed.starts_with("Boot") || trimmed.len() < 9 {
            continue;
        }
        let num = &trimmed[0..8];
        if !num[4..8].bytes().all(|b| b.is_ascii_hexdigit()) {
            continue;
        }
        let rest = &trimmed[8..];
        let (active, after_star) = if let Some(r) = rest.strip_prefix('*') {
            (true, r.trim())
        } else {
            (false, rest.trim())
        };
        let (label, target) = if let Some((l, t)) = after_star.split_once('\t') {
            (l.trim().to_string(), t.trim().to_string())
        } else {
            (after_star.to_string(), String::new())
        };
        entries.push(EfiBootEntry {
            boot_num: num.to_string(),
            active,
            label,
            target,
        });
    }
    entries
}

pub fn probe_mounted_boot_kernel(root_mount: &str) -> Option<KernelImage> {
    let boot_dir = if root_mount == "/" {
        Path::new("/boot").to_path_buf()
    } else {
        Path::new(root_mount).join("boot")
    };
    let entries = fs::read_dir(&boot_dir).ok()?;
    let mut kernels: Vec<(String, String)> = Vec::new();
    for entry in entries.flatten() {
        let fname = entry.file_name().to_string_lossy().to_string();
        if let Some(ver) = fname.strip_prefix("vmlinuz-") {
            kernels.push((ver.to_string(), entry.path().to_string_lossy().to_string()));
        }
    }
    kernels.sort_by(|a, b| b.0.cmp(&a.0));
    let (ver, vmlinuz) = kernels.into_iter().next()?;

    let initrd_candidates = [
        boot_dir.join(format!("initrd.img-{}", ver)),
        boot_dir.join(format!("initramfs-{}.img", ver)),
    ];
    let initrd = initrd_candidates
        .into_iter()
        .find(|p| p.exists())
        .map(|p| p.to_string_lossy().to_string());

    Some(KernelImage {
        vmlinuz,
        initrd,
        version: ver,
        source: KernelSource::LocalBoot,
    })
}

pub fn detect_live_kernel() -> Option<KernelImage> {
    let live_pairs = [
        ("/run/initramfs/live/casper/vmlinuz", "/run/initramfs/live/casper/initrd"),
        ("/cdrom/casper/vmlinuz", "/cdrom/casper/initrd"),
        ("/run/live/medium/casper/vmlinuz", "/run/live/medium/casper/initrd"),
    ];
    for (v, i) in live_pairs {
        if Path::new(v).exists() {
            return Some(KernelImage {
                vmlinuz: v.to_string(),
                initrd: Path::new(i).exists().then(|| i.to_string()),
                version: "Ammonite Live ISO kernel".to_string(),
                source: KernelSource::LiveIsoFallback,
            });
        }
    }
    probe_mounted_boot_kernel("/").map(|mut k| {
        k.source = KernelSource::LiveIsoFallback;
        k
    })
}

fn run_cmd(program: &str, args: &[&str]) -> Result<String, String> {
    let out = Command::new(program)
        .args(args)
        .output()
        .map_err(|e| format!("{}: {}", program, e))?;
    if out.status.success() {
        Ok(String::from_utf8_lossy(&out.stdout).to_string())
    } else {
        let stderr = String::from_utf8_lossy(&out.stderr).trim().to_string();
        Err(format!(
            "{} exited with {}: {}",
            program,
            out.status,
            if stderr.is_empty() { "no details" } else { &stderr }
        ))
    }
}

fn current_is_root() -> bool {
    fs::read_to_string("/proc/self/status")
        .ok()
        .and_then(|s| {
            s.lines()
                .find(|l| l.starts_with("Uid:"))
                .and_then(|l| l.split_whitespace().nth(2))
                .map(|euid| euid == "0")
        })
        .unwrap_or(false)
}

pub fn discover_system() -> DiscoveryReport {
    let is_root = current_is_root();
    let mut warnings = Vec::new();
    if !is_root {
        warnings.push(
            "Running without root privileges: discovery is read-only and unimported pools, LUKS headers, or kexec/mount actions require root.".to_string(),
        );
    }

    let now_epoch = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    let generated_at = format_epoch_utc(now_epoch);

    let live_kernel = detect_live_kernel();

    let linux_roots = match run_cmd(
        "lsblk",
        &[
            "--json",
            "-o",
            "NAME,PATH,FSTYPE,UUID,LABEL,SIZE,TYPE,MOUNTPOINT,PKNAME,PTTYPE,PARTLABEL",
        ],
    ) {
        Ok(json) => match parse_lsblk_json(&json) {
            Ok(v) => v,
            Err(e) => {
                warnings.push(e);
                Vec::new()
            }
        },
        Err(e) => {
            warnings.push(format!("lsblk probe skipped: {}", e));
            Vec::new()
        }
    };

    let mut zfs_pools = match run_cmd(
        "zpool",
        &["list", "-H", "-o", "name,health,size,alloc,free,altroot"],
    ) {
        Ok(txt) => parse_zpool_list(&txt),
        Err(e) => {
            warnings.push(format!("zpool list: {}", e));
            Vec::new()
        }
    };

    if is_root {
        match run_cmd("zpool", &["import"]) {
            Ok(txt) => {
                for p in parse_zpool_import_probe(&txt) {
                    if !zfs_pools.iter().any(|existing| existing.name == p.name) {
                        zfs_pools.push(p);
                    }
                }
            }
            Err(e) => {
                if !e.contains("no pools available to import") {
                    warnings.push(format!("zpool import probe: {}", e));
                }
            }
        }
    }

    let zfs_boot_envs = match run_cmd(
        "zfs",
        &[
            "list",
            "-H",
            "-p",
            "-o",
            "name,type,used,refer,mountpoint,canmount,creation,org.zfsbootmenu:commandline,org.zfsbootmenu:rootprefix,org.zfsbootmenu:active",
            "-t",
            "filesystem,snapshot",
        ],
    ) {
        Ok(txt) => parse_zfs_list(&txt),
        Err(e) => {
            warnings.push(format!("zfs list: {}", e));
            Vec::new()
        }
    };

    let efi_entries = match run_cmd("efibootmgr", &[]) {
        Ok(txt) => parse_efibootmgr(&txt),
        Err(e) => {
            warnings.push(format!("efibootmgr: {}", e));
            Vec::new()
        }
    };

    DiscoveryReport {
        generated_at,
        is_root,
        live_kernel,
        warnings,
        zfs_pools,
        zfs_boot_envs,
        linux_roots,
        efi_entries,
    }
}
