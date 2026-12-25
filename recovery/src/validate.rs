pub const MOUNT_BASE: &str = "/mnt/ammonite-recovery";

fn is_valid_zfs_component(s: &str) -> bool {
    if s.is_empty() || s.starts_with('-') || s == "." || s == ".." {
        return false;
    }
    s.bytes().all(|b| {
        b.is_ascii_alphanumeric() || matches!(b, b'_' | b'-' | b'.' | b':')
    })
}

pub fn validate_zfs_pool_name(name: &str) -> Result<(), String> {
    if name.is_empty() || name.len() > 255 {
        return Err("ZFS pool name must be 1..=255 characters".into());
    }
    if !name.bytes().next().map(|b| b.is_ascii_alphabetic()).unwrap_or(false) {
        return Err("ZFS pool name must start with an ASCII letter".into());
    }
    if !is_valid_zfs_component(name) {
        return Err(format!("Invalid ZFS pool name: '{}'", name));
    }
    Ok(())
}

pub fn validate_zfs_dataset(dataset: &str) -> Result<(), String> {
    if dataset.is_empty() || dataset.len() > 255 {
        return Err("ZFS dataset name must be 1..=255 characters".into());
    }
    if dataset.starts_with('-') || dataset.starts_with('/') || dataset.ends_with('/') {
        return Err(format!("Invalid ZFS dataset name: '{}'", dataset));
    }
    if dataset.contains('@') || dataset.contains("..") || dataset.contains("//") {
        return Err(format!("Invalid ZFS dataset name: '{}'", dataset));
    }
    let mut parts = dataset.split('/');
    let pool = parts.next().ok_or_else(|| "Missing pool component".to_string())?;
    validate_zfs_pool_name(pool)?;
    for comp in parts {
        if !is_valid_zfs_component(comp) {
            return Err(format!("Invalid ZFS dataset component '{}' in '{}'", comp, dataset));
        }
    }
    Ok(())
}

pub fn validate_zfs_snapshot(full_name: &str) -> Result<(), String> {
    let mut parts = full_name.split('@');
    let ds = parts.next().unwrap_or("");
    let snap = parts
        .next()
        .ok_or_else(|| format!("Snapshot must contain '@': '{}'", full_name))?;
    if parts.next().is_some() {
        return Err(format!("Snapshot must contain only one '@': '{}'", full_name));
    }
    validate_zfs_dataset(ds)?;
    if !is_valid_zfs_component(snap) {
        return Err(format!("Invalid ZFS snapshot name '{}' in '{}'", snap, full_name));
    }
    Ok(())
}

pub fn validate_device_path(path: &str) -> Result<(), String> {
    if !path.starts_with("/dev/") || path.len() <= 5 || path.len() > 255 {
        return Err(format!("Device path must start with /dev/: '{}'", path));
    }
    if path.contains("..") || path.contains("//") || path.ends_with('/') {
        return Err(format!("Invalid device path: '{}'", path));
    }
    if !path
        .bytes()
        .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'/' | b'-' | b'_' | b'.'))
    {
        return Err(format!("Disallowed characters in device path: '{}'", path));
    }
    Ok(())
}

pub fn validate_uuid(uuid: &str) -> Result<(), String> {
    if uuid.is_empty() || uuid.len() > 128 || uuid.starts_with('-') {
        return Err(format!("Invalid UUID: '{}'", uuid));
    }
    if !uuid.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'-') {
        return Err(format!("Disallowed characters in UUID: '{}'", uuid));
    }
    Ok(())
}

pub fn validate_mountpoint(path: &str) -> Result<(), String> {
    let prefix = format!("{}/", MOUNT_BASE);
    if !path.starts_with(&prefix) || path.len() <= prefix.len() || path.len() > 255 {
        return Err(format!("Mountpoint must be under {}/: '{}'", MOUNT_BASE, path));
    }
    if path.contains("..") || path.contains("//") || path.ends_with('/') {
        return Err(format!("Invalid mountpoint: '{}'", path));
    }
    if !path
        .bytes()
        .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'/' | b'-' | b'_' | b'.'))
    {
        return Err(format!("Disallowed characters in mountpoint: '{}'", path));
    }
    Ok(())
}

pub fn validate_luks_mapper_name(name: &str) -> Result<(), String> {
    if !name.starts_with("ammonite-luks-") || name.len() <= 14 || name.len() > 128 {
        return Err(format!(
            "LUKS mapper name must start with 'ammonite-luks-': '{}'",
            name
        ));
    }
    if !name
        .bytes()
        .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_'))
    {
        return Err(format!("Disallowed characters in LUKS mapper name: '{}'", name));
    }
    Ok(())
}

pub fn validate_kernel_path(path: &str) -> Result<(), String> {
    if !path.starts_with('/') || path.len() <= 1 || path.len() > 255 {
        return Err(format!("Kernel/initrd path must be absolute: '{}'", path));
    }
    if path.contains("..") || path.contains("//") || path.ends_with('/') {
        return Err(format!("Invalid kernel/initrd path: '{}'", path));
    }
    if !path
        .bytes()
        .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'/' | b'-' | b'_' | b'.' | b'+'))
    {
        return Err(format!("Disallowed characters in kernel/initrd path: '{}'", path));
    }
    Ok(())
}

pub fn validate_cmdline_fragment(s: &str) -> Result<(), String> {
    if s.bytes().any(|b| matches!(b, 0 | 10 | 13 | 96 | b';' | b'|' | b'&' | b'$')) {
        return Err("Kernel command line contains disallowed control or shell metacharacters".into());
    }
    if s.len() > 2048 {
        return Err("Kernel command line fragment exceeds 2048 bytes".into());
    }
    Ok(())
}

pub fn sanitize_mount_slug(name: &str) -> String {
    let mut out = String::with_capacity(name.len());
    for b in name.bytes() {
        if b.is_ascii_alphanumeric() || b == b'-' || b == b'_' {
            out.push(b as char);
        } else {
            out.push('_');
        }
    }
    let trimmed = out.trim_matches('_');
    if trimmed.is_empty() {
        "target".to_string()
    } else {
        trimmed.chars().take(64).collect()
    }
}
