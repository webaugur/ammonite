use std::env;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::{Command, Output};

pub const HELPER_PATH: &str = "/usr/libexec/ammonite-recovery-helper";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ElevationMethod {
    DirectRoot,
    SudoNoPass,
    Pkexec,
    None,
}

pub fn current_is_root() -> bool {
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

pub fn resolve_helper_path() -> Option<PathBuf> {
    let installed = Path::new(HELPER_PATH);
    if installed.is_file() {
        return Some(installed.to_path_buf());
    }
    if let Ok(exe) = env::current_exe() {
        let sibling = exe.with_file_name("ammonite-recovery-helper");
        if sibling.is_file() {
            return Some(sibling);
        }
    }
    None
}

pub fn detect_elevation_method() -> ElevationMethod {
    if current_is_root() {
        return ElevationMethod::DirectRoot;
    }
    if Command::new("sudo")
        .args(["-n", "true"])
        .output()
        .map(|o| o.status.success())
        .unwrap_or(false)
    {
        return ElevationMethod::SudoNoPass;
    }
    if Path::new("/usr/bin/pkexec").is_file() {
        return ElevationMethod::Pkexec;
    }
    ElevationMethod::None
}

/// Run the validated root helper with the given subcommand arguments.
/// When `allow_pkexec` is false (used for passive startup discovery), only
/// DirectRoot or passwordless `sudo -n` are used so we never pop up an
/// unexpected polkit dialog on an installed desktop.
pub fn run_privileged_helper(args: &[String], allow_pkexec: bool) -> Result<Output, String> {
    let helper = resolve_helper_path().ok_or_else(|| {
        format!(
            "Privileged helper not found at {} (reinstall ammonite-recovery)",
            HELPER_PATH
        )
    })?;
    let helper_str = helper.to_string_lossy().to_string();

    match detect_elevation_method() {
        ElevationMethod::DirectRoot => Command::new(&helper)
            .args(args)
            .output()
            .map_err(|e| format!("Failed to spawn {}: {}", helper_str, e)),
        ElevationMethod::SudoNoPass => {
            let mut cmd = Command::new("sudo");
            cmd.arg("-n").arg(&helper).args(args);
            cmd.output()
                .map_err(|e| format!("Failed to spawn sudo -n {}: {}", helper_str, e))
        }
        ElevationMethod::Pkexec if allow_pkexec => {
            let mut cmd = Command::new("pkexec");
            cmd.arg(&helper).args(args);
            cmd.output()
                .map_err(|e| format!("Failed to spawn pkexec {}: {}", helper_str, e))
        }
        ElevationMethod::Pkexec => Err(
            "Passwordless sudo unavailable; skipping interactive pkexec during passive probe"
                .to_string(),
        ),
        ElevationMethod::None => Err(
            "No root elevation method available (neither root, passwordless sudo, nor pkexec)"
                .to_string(),
        ),
    }
}
