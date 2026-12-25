use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum KernelSource {
    LocalBoot,
    LiveIsoFallback,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct KernelImage {
    pub vmlinuz: String,
    pub initrd: Option<String>,
    pub version: String,
    pub source: KernelSource,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ZfsPool {
    pub name: String,
    pub health: String,
    pub size: String,
    pub alloc: String,
    pub free: String,
    pub imported: bool,
    pub altroot: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ZfsSnapshot {
    pub full_name: String,
    pub dataset: String,
    pub snap_name: String,
    pub used: u64,
    pub refer: u64,
    pub creation_epoch: u64,
    pub creation_human: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ZfsBootEnv {
    pub dataset: String,
    pub pool: String,
    pub name: String,
    pub mountpoint: String,
    pub canmount: String,
    pub used: u64,
    pub refer: u64,
    pub active: bool,
    pub commandline: Option<String>,
    pub rootprefix: Option<String>,
    pub kernel: Option<KernelImage>,
    pub snapshots: Vec<ZfsSnapshot>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum ContainerKind {
    Direct,
    Lvm,
    Luks,
    MdRaid,
}

impl ContainerKind {
    pub fn label(&self) -> &'static str {
        match self {
            ContainerKind::Direct => "Direct",
            ContainerKind::Lvm => "LVM",
            ContainerKind::Luks => "LUKS",
            ContainerKind::MdRaid => "mdraid",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LinuxRoot {
    pub id: String,
    pub label: String,
    pub device: String,
    pub fstype: String,
    pub uuid: Option<String>,
    pub size: String,
    pub mountpoint: Option<String>,
    pub container: ContainerKind,
    pub backing_device: Option<String>,
    pub kernel: Option<KernelImage>,
    pub needs_live_kernel_fallback: bool,
    pub notes: Vec<String>,
}

impl LinuxRoot {
    pub fn is_linux_bootable(&self) -> bool {
        matches!(
            self.fstype.as_str(),
            "ext4" | "ext3" | "btrfs" | "xfs" | "f2fs" | "crypto_LUKS" | "linux_raid_member"
        )
    }

    pub fn is_mountable(&self) -> bool {
        !matches!(self.fstype.as_str(), "zfs_member" | "linux_raid_member")
    }

    pub fn volume_badge(&self) -> &'static str {
        match self.fstype.as_str() {
            "vfat" => {
                let upper = self.label.to_ascii_uppercase();
                let notes_efi = self.notes.iter().any(|n| n.to_ascii_uppercase().contains("EFI"));
                if upper.contains("EFI") || upper.contains("ESP") || notes_efi {
                    "EFI / FAT"
                } else {
                    "FAT / DOS"
                }
            }
            "ntfs" => "Windows / NTFS",
            "exfat" => "exFAT",
            "hfsplus" => "macOS / HFS+",
            "iso9660" => "ISO / Optical",
            "zfs_member" => "ZFS member",
            "crypto_LUKS" => "LUKS",
            "linux_raid_member" => "mdraid",
            _ => "Linux",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct EfiBootEntry {
    pub boot_num: String,
    pub active: bool,
    pub label: String,
    pub target: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct DiscoveryReport {
    pub generated_at: String,
    pub is_root: bool,
    pub live_kernel: Option<KernelImage>,
    pub warnings: Vec<String>,
    pub zfs_pools: Vec<ZfsPool>,
    pub zfs_boot_envs: Vec<ZfsBootEnv>,
    pub linux_roots: Vec<LinuxRoot>,
    pub efi_entries: Vec<EfiBootEntry>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PlannedCommand {
    pub program: String,
    pub args: Vec<String>,
    pub description: String,
}

impl PlannedCommand {
    pub fn new(
        program: impl Into<String>,
        args: Vec<String>,
        description: impl Into<String>,
    ) -> Self {
        Self {
            program: program.into(),
            args,
            description: description.into(),
        }
    }

    pub fn to_display_string(&self) -> String {
        let mut parts = Vec::with_capacity(self.args.len() + 1);
        parts.push(shell_quote_display(&self.program));
        for a in &self.args {
            parts.push(shell_quote_display(a));
        }
        parts.join(" ")
    }
}

fn shell_quote_display(s: &str) -> String {
    if !s.is_empty()
        && s.bytes().all(|b| {
            b.is_ascii_alphanumeric() || matches!(b, b'/' | b'-' | b'_' | b'.' | b':' | b'=' | b'@' | b',')
        })
    {
        s.to_string()
    } else {
        format!("'{}'", s.replace('\'', "'\\''"))
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ActionPlan {
    pub title: String,
    pub summary: String,
    pub kernel_info: Option<String>,
    pub cmdline: Option<String>,
    pub commands: Vec<PlannedCommand>,
    pub dangerous: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ExecutionResult {
    pub ok: bool,
    pub dry_run: bool,
    pub log: String,
}

pub fn format_bytes(bytes: u64) -> String {
    const UNITS: [&str; 5] = ["B", "KiB", "MiB", "GiB", "TiB"];
    let mut val = bytes as f64;
    let mut idx = 0;
    while val >= 1024.0 && idx < UNITS.len() - 1 {
        val /= 1024.0;
        idx += 1;
    }
    if idx == 0 {
        format!("{} B", bytes)
    } else {
        format!("{:.1} {}", val, UNITS[idx])
    }
}

/// Convert Unix epoch seconds to an ISO-8601 UTC timestamp string (YYYY-MM-DD HH:MM UTC)
/// without external date/time crates.
pub fn format_epoch_utc(epoch: u64) -> String {
    if epoch == 0 {
        return "-".to_string();
    }
    let days = (epoch / 86_400) as i64;
    let rem = epoch % 86_400;
    let hour = rem / 3600;
    let min = (rem % 3600) / 60;

    // Howard Hinnant's civil_from_days algorithm (days since 1970-01-01)
    let z = days + 719_468;
    let era = if z >= 0 { z } else { z - 146_096 } / 146_097;
    let doe = (z - era * 146_097) as u64;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146_096) / 365;
    let y = (yoe as i64) + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let m = if mp < 10 { mp + 3 } else { mp - 9 };
    let year = if m <= 2 { y + 1 } else { y };

    format!("{:04}-{:02}-{:02} {:02}:{:02} UTC", year, m, d, hour, min)
}
