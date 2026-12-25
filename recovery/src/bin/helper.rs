use std::env;
use std::path::Path;
use std::process::{Command, ExitCode};

use ammonite_recovery::validate::{
    validate_cmdline_fragment, validate_device_path, validate_kernel_path,
    validate_luks_mapper_name, validate_mountpoint, validate_zfs_dataset, validate_zfs_pool_name,
    validate_zfs_snapshot, MOUNT_BASE,
};

fn run_passthrough(program: &str, args: &[&str]) -> ExitCode {
    match Command::new(program).args(args).status() {
        Ok(status) => match status.code() {
            Some(code) => ExitCode::from((code & 0xff) as u8),
            None => ExitCode::FAILURE,
        },
        Err(e) => {
            eprintln!("ammonite-recovery-helper: failed to run '{}': {}", program, e);
            ExitCode::FAILURE
        }
    }
}

fn ensure_zfs_module_loaded() {
    if Path::new("/sys/module/zfs").exists() {
        return;
    }
    let modprobe = if Path::new("/usr/sbin/modprobe").is_file() {
        "/usr/sbin/modprobe"
    } else {
        "modprobe"
    };
    let _ = Command::new(modprobe).arg("zfs").status();
}

fn main() -> ExitCode {
    let args: Vec<String> = env::args().skip(1).collect();
    if args.is_empty() {
        eprintln!("Usage: ammonite-recovery-helper <subcommand> [args...]");
        return ExitCode::from(2);
    }

    let sub = args[0].as_str();
    let rest = &args[1..];

    match sub {
        "probe-zfs-import" => {
            if !rest.is_empty() {
                eprintln!("probe-zfs-import takes no arguments");
                return ExitCode::from(2);
            }
            ensure_zfs_module_loaded();
            run_passthrough("zpool", &["import"])
        }
        "zpool-import" => {
            // Accepts: zpool-import [-f] <pool> [--readonly]  (flags may also
            // follow the pool). -f is always passed to zpool so a Live USB whose
            // hostid differs from the installed system can still import
            // (webaugur/ammonite#53).
            let mut pool: Option<&str> = None;
            let mut readonly = false;
            let mut bad = false;
            for a in rest {
                match a.as_str() {
                    "-f" | "--force" => {}
                    "--readonly" => readonly = true,
                    other if other.starts_with('-') => bad = true,
                    other => {
                        if pool.is_some() {
                            bad = true;
                        }
                        pool = Some(other);
                    }
                }
            }
            let Some(pool) = pool.filter(|_| !bad) else {
                eprintln!("Usage: zpool-import [-f] <pool> [--readonly]");
                return ExitCode::from(2);
            };
            if let Err(e) = validate_zfs_pool_name(pool) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            let mut zargs = vec!["import", "-f", "-N", "-R", MOUNT_BASE];
            if readonly {
                zargs.push("-o");
                zargs.push("readonly=on");
            }
            zargs.push(pool);
            run_passthrough("zpool", &zargs)
        }
        "zpool-export" => {
            let [pool] = rest else {
                eprintln!("Usage: zpool-export <pool>");
                return ExitCode::from(2);
            };
            if let Err(e) = validate_zfs_pool_name(pool) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            run_passthrough("zpool", &["export", pool])
        }
        "zfs-clone" => {
            let [snap, target] = rest else {
                eprintln!("Usage: zfs-clone <snapshot> <target-dataset>");
                return ExitCode::from(2);
            };
            if let Err(e) = validate_zfs_snapshot(snap) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            if let Err(e) = validate_zfs_dataset(target) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            if !target.contains('/') {
                eprintln!("Validation error: target dataset must include pool/path");
                return ExitCode::from(2);
            }
            run_passthrough(
                "zfs",
                &[
                    "clone",
                    "-o",
                    "mountpoint=/",
                    "-o",
                    "canmount=noauto",
                    snap,
                    target,
                ],
            )
        }
        "zfs-promote" => {
            let [ds] = rest else {
                eprintln!("Usage: zfs-promote <dataset>");
                return ExitCode::from(2);
            };
            if let Err(e) = validate_zfs_dataset(ds) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            run_passthrough("zfs", &["promote", ds])
        }
        "zfs-set-active" => {
            let [ds] = rest else {
                eprintln!("Usage: zfs-set-active <dataset>");
                return ExitCode::from(2);
            };
            if let Err(e) = validate_zfs_dataset(ds) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            run_passthrough("zfs", &["set", "org.zfsbootmenu:active=on", ds])
        }
        "mkdir" => {
            let [mp] = rest else {
                eprintln!("Usage: mkdir <mountpoint>");
                return ExitCode::from(2);
            };
            if let Err(e) = validate_mountpoint(mp) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            run_passthrough("mkdir", &["-p", mp])
        }
        "mount-zfs" => {
            let [target, mp, mode] = rest else {
                eprintln!("Usage: mount-zfs <dataset|snapshot> <mountpoint> <ro|rw>");
                return ExitCode::from(2);
            };
            let valid_target = if target.contains('@') {
                validate_zfs_snapshot(target)
            } else {
                validate_zfs_dataset(target)
            };
            if let Err(e) = valid_target {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            if let Err(e) = validate_mountpoint(mp) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            let opts = match mode.as_str() {
                "ro" => "ro,zfsutil",
                "rw" if !target.contains('@') => "rw,zfsutil",
                _ => {
                    eprintln!("Validation error: invalid mount mode '{}'", mode);
                    return ExitCode::from(2);
                }
            };
            run_passthrough("mount", &["-t", "zfs", "-o", opts, target, mp])
        }
        "mount-dev" => {
            let [dev, mp, mode] = rest else {
                eprintln!("Usage: mount-dev <device> <mountpoint> <ro|rw>");
                return ExitCode::from(2);
            };
            if let Err(e) = validate_device_path(dev) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            if let Err(e) = validate_mountpoint(mp) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            let opts = match mode.as_str() {
                "ro" => "ro",
                "rw" => "rw",
                _ => {
                    eprintln!("Validation error: invalid mount mode '{}'", mode);
                    return ExitCode::from(2);
                }
            };
            run_passthrough("mount", &["-o", opts, dev, mp])
        }
        "umount" => {
            let [mp] = rest else {
                eprintln!("Usage: umount <mountpoint>");
                return ExitCode::from(2);
            };
            if let Err(e) = validate_mountpoint(mp) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            run_passthrough("umount", &[mp])
        }
        "cryptsetup-open" => {
            let (dev, mapper, readonly) = match rest {
                [d, m] => (d.as_str(), m.as_str(), false),
                [d, m, flag] if flag == "--readonly" => (d.as_str(), m.as_str(), true),
                _ => {
                    eprintln!("Usage: cryptsetup-open <device> <mapper> [--readonly]");
                    return ExitCode::from(2);
                }
            };
            if let Err(e) = validate_device_path(dev) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            if let Err(e) = validate_luks_mapper_name(mapper) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            let mut cargs = vec!["open"];
            if readonly {
                cargs.push("--readonly");
            }
            cargs.push(dev);
            cargs.push(mapper);
            run_passthrough("cryptsetup", &cargs)
        }
        "kexec-load" => {
            let (vmlinuz, cmdline, initrd) = match rest {
                [v, c] => (v.as_str(), c.as_str(), None),
                [v, c, flag, i] if flag == "--initrd" => (v.as_str(), c.as_str(), Some(i.as_str())),
                _ => {
                    eprintln!("Usage: kexec-load <vmlinuz> <cmdline> [--initrd <initrd>]");
                    return ExitCode::from(2);
                }
            };
            if let Err(e) = validate_kernel_path(vmlinuz) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            if let Some(i) = initrd {
                if let Err(e) = validate_kernel_path(i) {
                    eprintln!("Validation error: {}", e);
                    return ExitCode::from(2);
                }
            }
            if let Err(e) = validate_cmdline_fragment(cmdline) {
                eprintln!("Validation error: {}", e);
                return ExitCode::from(2);
            }
            let mut kargs: Vec<String> = vec!["-l".into(), vmlinuz.into()];
            if let Some(i) = initrd {
                kargs.push(format!("--initrd={}", i));
            }
            kargs.push(format!("--command-line={}", cmdline));
            let karg_refs: Vec<&str> = kargs.iter().map(String::as_str).collect();
            run_passthrough("kexec", &karg_refs)
        }
        "kexec-exec" => {
            if !rest.is_empty() {
                eprintln!("kexec-exec takes no arguments");
                return ExitCode::from(2);
            }
            let _ = Command::new("sync").status();
            run_passthrough("kexec", &["-e"])
        }
        "sync" => {
            if !rest.is_empty() {
                eprintln!("sync takes no arguments");
                return ExitCode::from(2);
            }
            run_passthrough("sync", &[])
        }
        other => {
            eprintln!("ammonite-recovery-helper: unknown subcommand '{}'", other);
            ExitCode::from(2)
        }
    }
}
