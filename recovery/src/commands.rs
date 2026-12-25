use std::process::Command;

use crate::helper_client::{current_is_root, run_privileged_helper};
use crate::model::{
    ActionPlan, ContainerKind, ExecutionResult, KernelImage, KernelSource, LinuxRoot,
    PlannedCommand, ZfsBootEnv, ZfsSnapshot,
};
use crate::validate::{
    sanitize_mount_slug, validate_cmdline_fragment, validate_device_path, validate_mountpoint,
    validate_uuid, validate_zfs_dataset, validate_zfs_pool_name, validate_zfs_snapshot, MOUNT_BASE,
};

fn pick_kernel<'a>(
    local: Option<&'a KernelImage>,
    live: Option<&'a KernelImage>,
) -> Result<&'a KernelImage, String> {
    local.or(live).ok_or_else(|| {
        "No local kernel/initrd found and no Live ISO fallback kernel is available".to_string()
    })
}

fn build_kexec_commands(kernel: &KernelImage, cmdline: &str) -> Vec<PlannedCommand> {
    let mut args = vec!["-l".to_string(), kernel.vmlinuz.clone()];
    if let Some(initrd) = &kernel.initrd {
        args.push(format!("--initrd={}", initrd));
    }
    args.push(format!("--command-line={}", cmdline));

    vec![
        PlannedCommand::new(
            "kexec",
            args,
            format!("Load kernel {} into kexec", kernel.version),
        ),
        PlannedCommand::new("sync", vec![], "Flush filesystem buffers before kexec"),
        PlannedCommand::new("kexec", vec!["-e".to_string()], "Execute loaded kernel immediately"),
    ]
}

pub fn plan_kexec_zfs_be(
    be: &ZfsBootEnv,
    snap: Option<&ZfsSnapshot>,
    live_kernel: Option<&KernelImage>,
    extra_cmdline: &str,
) -> Result<ActionPlan, String> {
    validate_zfs_dataset(&be.dataset)?;
    validate_cmdline_fragment(extra_cmdline)?;
    let kernel = pick_kernel(be.kernel.as_ref(), live_kernel)?;

    let (root_arg, target_label, ro_note) = if let Some(s) = snap {
        validate_zfs_snapshot(&s.full_name)?;
        (
            format!("root=ZFS={} ro", s.full_name),
            s.full_name.clone(),
            " (read-only snapshot boot; clone first for a writable boot environment)",
        )
    } else {
        (
            format!("root=ZFS={}", be.dataset),
            be.dataset.clone(),
            "",
        )
    };

    let base_opts = be
        .commandline
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .unwrap_or("quiet splash");
    validate_cmdline_fragment(base_opts)?;

    let mut cmdline = format!("{} {}", root_arg, base_opts);
    let extra = extra_cmdline.trim();
    if !extra.is_empty() {
        cmdline.push(' ');
        cmdline.push_str(extra);
    }

    let source_label = match kernel.source {
        KernelSource::LocalBoot => "Local /boot kernel",
        KernelSource::LiveIsoFallback => "Live ISO kernel fallback",
    };
    let kernel_info = format!(
        "{} ({})\n  vmlinuz: {}\n  initrd:  {}",
        kernel.version,
        source_label,
        kernel.vmlinuz,
        kernel.initrd.as_deref().unwrap_or("<none>")
    );

    Ok(ActionPlan {
        title: format!("Boot ZFS Target via kexec: {}", target_label),
        summary: format!(
            "Loads {} and immediately kexec-boots {}{}.",
            source_label, target_label, ro_note
        ),
        kernel_info: Some(kernel_info),
        cmdline: Some(cmdline.clone()),
        commands: build_kexec_commands(kernel, &cmdline),
        dangerous: true,
    })
}

pub fn plan_kexec_linux_root(
    root: &LinuxRoot,
    live_kernel: Option<&KernelImage>,
    extra_cmdline: &str,
) -> Result<ActionPlan, String> {
    if !root.is_linux_bootable() {
        return Err(format!(
            "Volume '{}' ({}) is not a Linux root filesystem and cannot be booted via Linux kexec",
            root.label, root.fstype
        ));
    }
    validate_device_path(&root.device)?;
    validate_cmdline_fragment(extra_cmdline)?;
    let kernel = pick_kernel(root.kernel.as_ref(), live_kernel)?;

    let root_arg = if let Some(uuid) = &root.uuid {
        validate_uuid(uuid)?;
        if root.container == ContainerKind::Luks {
            format!("rd.luks.uuid={} root=/dev/mapper/luks-{}", uuid, uuid)
        } else {
            format!("root=UUID={}", uuid)
        }
    } else {
        format!("root={}", root.device)
    };

    let mut cmdline = format!("{} ro quiet splash", root_arg);
    let extra = extra_cmdline.trim();
    if !extra.is_empty() {
        cmdline.push(' ');
        cmdline.push_str(extra);
    }

    let source_label = match kernel.source {
        KernelSource::LocalBoot => "Local /boot kernel",
        KernelSource::LiveIsoFallback => "Live ISO kernel fallback",
    };
    let kernel_info = format!(
        "{} ({})\n  vmlinuz: {}\n  initrd:  {}",
        kernel.version,
        source_label,
        kernel.vmlinuz,
        kernel.initrd.as_deref().unwrap_or("<none>")
    );

    Ok(ActionPlan {
        title: format!("Boot Linux Root via kexec: {} ({})", root.label, root.device),
        summary: format!(
            "Loads {} and immediately kexec-boots {} [{} / {}].",
            source_label,
            root.device,
            root.fstype,
            root.container.label()
        ),
        kernel_info: Some(kernel_info),
        cmdline: Some(cmdline.clone()),
        commands: build_kexec_commands(kernel, &cmdline),
        dangerous: true,
    })
}

pub fn plan_clone_snapshot(
    snap: &ZfsSnapshot,
    target_dataset: &str,
    promote: bool,
) -> Result<ActionPlan, String> {
    validate_zfs_snapshot(&snap.full_name)?;
    validate_zfs_dataset(target_dataset)?;
    if !target_dataset.contains('/') {
        return Err("Target boot environment dataset must include pool/path (e.g. rpool/ROOT/recovery)".into());
    }

    let mut commands = vec![PlannedCommand::new(
        "zfs",
        vec![
            "clone".into(),
            "-o".into(),
            "mountpoint=/".into(),
            "-o".into(),
            "canmount=noauto".into(),
            snap.full_name.clone(),
            target_dataset.to_string(),
        ],
        format!("Clone snapshot {} into new boot environment {}", snap.full_name, target_dataset),
    )];

    if promote {
        commands.push(PlannedCommand::new(
            "zfs",
            vec!["promote".into(), target_dataset.to_string()],
            format!("Promote {} so it no longer depends on the origin dataset", target_dataset),
        ));
    }

    commands.push(PlannedCommand::new(
        "zfs",
        vec![
            "set".into(),
            "org.zfsbootmenu:active=on".into(),
            target_dataset.to_string(),
        ],
        format!("Mark {} active for ZFSBootMenu / recovery boot", target_dataset),
    ));

    Ok(ActionPlan {
        title: format!("Clone ZFS Snapshot → {}", target_dataset),
        summary: format!(
            "Creates writable boot environment {} from {}{}.",
            target_dataset,
            snap.full_name,
            if promote { " and promotes it" } else { "" }
        ),
        kernel_info: None,
        cmdline: None,
        commands,
        dangerous: promote,
    })
}

pub fn default_mountpoint_for(name: &str) -> String {
    format!("{}/{}", MOUNT_BASE, sanitize_mount_slug(name))
}

pub fn plan_mount_zfs(
    pool: &str,
    pool_imported: bool,
    target: &str,
    mountpoint: &str,
    read_write: bool,
) -> Result<ActionPlan, String> {
    validate_zfs_pool_name(pool)?;
    let is_snapshot = target.contains('@');
    if is_snapshot {
        validate_zfs_snapshot(target)?;
    } else {
        validate_zfs_dataset(target)?;
    }
    validate_mountpoint(mountpoint)?;

    let effective_rw = read_write && !is_snapshot;
    let mut commands = Vec::new();

    if !pool_imported {
        let mut import_args = vec![
            "import".into(),
            "-N".into(),
            "-R".into(),
            MOUNT_BASE.into(),
        ];
        if !effective_rw {
            import_args.push("-o".into());
            import_args.push("readonly=on".into());
        }
        import_args.push(pool.to_string());
        commands.push(PlannedCommand::new(
            "zpool",
            import_args,
            format!("Import ZFS pool {} without auto-mounting datasets", pool),
        ));
    }

    commands.push(PlannedCommand::new(
        "mkdir",
        vec!["-p".into(), mountpoint.to_string()],
        format!("Create mount directory {}", mountpoint),
    ));

    let mode = if effective_rw { "rw,zfsutil" } else { "ro,zfsutil" };
    commands.push(PlannedCommand::new(
        "mount",
        vec![
            "-t".into(),
            "zfs".into(),
            "-o".into(),
            mode.into(),
            target.to_string(),
            mountpoint.to_string(),
        ],
        format!(
            "Mount {} at {} ({})",
            target,
            mountpoint,
            if effective_rw { "READ-WRITE" } else { "read-only" }
        ),
    ));

    Ok(ActionPlan {
        title: format!(
            "Mount ZFS {} ({})",
            if is_snapshot { "Snapshot" } else { "Dataset" },
            if effective_rw { "Read-Write" } else { "Read-Only" }
        ),
        summary: format!("Mounts {} at {}.", target, mountpoint),
        kernel_info: None,
        cmdline: None,
        commands,
        dangerous: effective_rw,
    })
}

/// Import a whole ZFS pool without mounting any dataset (-N) under the recovery
/// altroot, forcing (-f) past a hostid mismatch between Live USB and the
/// installed system. Read-only imports (-o readonly=on) never write to the pool
/// (webaugur/ammonite#53).
pub fn plan_import_zfs_pool(pool: &str, readonly: bool) -> Result<ActionPlan, String> {
    validate_zfs_pool_name(pool)?;
    let mut import_args = vec![
        "import".to_string(),
        "-f".to_string(),
        "-N".to_string(),
        "-R".to_string(),
        MOUNT_BASE.to_string(),
    ];
    if readonly {
        import_args.push("-o".to_string());
        import_args.push("readonly=on".to_string());
    }
    import_args.push(pool.to_string());

    let mode = if readonly { "Read-Only" } else { "Read-Write" };
    let summary = if readonly {
        format!(
            "Imports ZFS pool {} read-only without mounting datasets, so its boot environments and snapshots become visible. Safe on Live USB: -N mounts nothing, -o readonly=on writes nothing, and -f handles a Live USB hostid that differs from the installed system.",
            pool
        )
    } else {
        format!(
            "Imports ZFS pool {} read-write without mounting datasets, for rollback, repair, or clone operations. -f handles a Live USB hostid that differs from the installed system.",
            pool
        )
    };

    Ok(ActionPlan {
        title: format!("Import ZFS Pool {}: {}", mode, pool),
        summary,
        kernel_info: None,
        cmdline: None,
        commands: vec![PlannedCommand::new(
            "zpool",
            import_args,
            format!(
                "Import ZFS pool {} {} without auto-mounting datasets",
                pool,
                if readonly { "read-only" } else { "read-write" }
            ),
        )],
        dangerous: !readonly,
    })
}

/// Export an imported ZFS pool so it can be cleanly released before reboot or
/// kexec (webaugur/ammonite#53).
pub fn plan_export_zfs_pool(pool: &str) -> Result<ActionPlan, String> {
    validate_zfs_pool_name(pool)?;
    Ok(ActionPlan {
        title: format!("Export ZFS Pool: {}", pool),
        summary: format!(
            "Exports ZFS pool {} so it is released cleanly before reboot or kexec.",
            pool
        ),
        kernel_info: None,
        cmdline: None,
        commands: vec![PlannedCommand::new(
            "zpool",
            vec!["export".to_string(), pool.to_string()],
            format!("Export ZFS pool {}", pool),
        )],
        dangerous: false,
    })
}

pub fn plan_mount_linux_root(
    root: &LinuxRoot,
    mountpoint: &str,
    read_write: bool,
) -> Result<ActionPlan, String> {
    if !root.is_mountable() {
        return Err(format!(
            "Volume '{}' ({}) cannot be mounted directly; use the ZFS Pools or mdraid tools instead",
            root.label, root.fstype
        ));
    }
    validate_device_path(&root.device)?;
    validate_mountpoint(mountpoint)?;

    let effective_rw = read_write && root.fstype != "iso9660";
    let mut commands = Vec::new();
    let mount_dev = if root.container == ContainerKind::Luks {
        let mapper_name = format!("ammonite-luks-{}", sanitize_mount_slug(&root.label));
        let mut args = vec!["open".into()];
        if !effective_rw {
            args.push("--readonly".into());
        }
        args.push(root.device.clone());
        args.push(mapper_name.clone());
        commands.push(PlannedCommand::new(
            "cryptsetup",
            args,
            format!("Unlock LUKS container {} as /dev/mapper/{}", root.device, mapper_name),
        ));
        format!("/dev/mapper/{}", mapper_name)
    } else {
        root.device.clone()
    };

    commands.push(PlannedCommand::new(
        "mkdir",
        vec!["-p".into(), mountpoint.to_string()],
        format!("Create mount directory {}", mountpoint),
    ));

    let mode = if effective_rw { "rw" } else { "ro" };
    commands.push(PlannedCommand::new(
        "mount",
        vec!["-o".into(), mode.into(), mount_dev.clone(), mountpoint.to_string()],
        format!(
            "Mount {} at {} ({})",
            mount_dev,
            mountpoint,
            if effective_rw { "READ-WRITE" } else { "read-only" }
        ),
    ));

    Ok(ActionPlan {
        title: format!(
            "Mount {} ({})",
            root.label,
            if effective_rw { "Read-Write" } else { "Read-Only" }
        ),
        summary: format!("Mounts {} at {}.", root.device, mountpoint),
        kernel_info: None,
        cmdline: None,
        commands,
        dangerous: effective_rw,
    })
}

/// Translate a PlannedCommand into validated `ammonite-recovery-helper` arguments
/// so the GUI never needs to run as root.
pub fn planned_command_to_helper_args(cmd: &PlannedCommand) -> Result<Vec<String>, String> {
    let args: Vec<&str> = cmd.args.iter().map(String::as_str).collect();
    match (cmd.program.as_str(), args.as_slice()) {
        ("zpool", ["import", "-N", "-R", MOUNT_BASE, pool]) => {
            Ok(vec!["zpool-import".into(), (*pool).into()])
        }
        ("zpool", ["import", "-N", "-R", MOUNT_BASE, "-o", "readonly=on", pool]) => Ok(vec![
            "zpool-import".into(),
            (*pool).into(),
            "--readonly".into(),
        ]),
        ("zpool", ["import", "-f", "-N", "-R", MOUNT_BASE, pool]) => {
            Ok(vec!["zpool-import".into(), "-f".into(), (*pool).into()])
        }
        ("zpool", ["import", "-f", "-N", "-R", MOUNT_BASE, "-o", "readonly=on", pool]) => Ok(vec![
            "zpool-import".into(),
            "-f".into(),
            (*pool).into(),
            "--readonly".into(),
        ]),
        ("zpool", ["export", pool]) => Ok(vec!["zpool-export".into(), (*pool).into()]),
        ("zfs", ["clone", "-o", "mountpoint=/", "-o", "canmount=noauto", snap, target]) => Ok(vec![
            "zfs-clone".into(),
            (*snap).into(),
            (*target).into(),
        ]),
        ("zfs", ["promote", ds]) => Ok(vec!["zfs-promote".into(), (*ds).into()]),
        ("zfs", ["set", "org.zfsbootmenu:active=on", ds]) => {
            Ok(vec!["zfs-set-active".into(), (*ds).into()])
        }
        ("mkdir", ["-p", mp]) => Ok(vec!["mkdir".into(), (*mp).into()]),
        ("mount", ["-t", "zfs", "-o", mode, target, mp]) => {
            let short = match *mode {
                "ro,zfsutil" => "ro",
                "rw,zfsutil" => "rw",
                other => return Err(format!("Unsupported ZFS mount options: {}", other)),
            };
            Ok(vec![
                "mount-zfs".into(),
                (*target).into(),
                (*mp).into(),
                short.into(),
            ])
        }
        ("mount", ["-o", mode, dev, mp]) if *mode == "ro" || *mode == "rw" => Ok(vec![
            "mount-dev".into(),
            (*dev).into(),
            (*mp).into(),
            (*mode).into(),
        ]),
        ("umount", [mp]) => Ok(vec!["umount".into(), (*mp).into()]),
        ("cryptsetup", ["open", dev, mapper]) => Ok(vec![
            "cryptsetup-open".into(),
            (*dev).into(),
            (*mapper).into(),
        ]),
        ("cryptsetup", ["open", "--readonly", dev, mapper]) => Ok(vec![
            "cryptsetup-open".into(),
            (*dev).into(),
            (*mapper).into(),
            "--readonly".into(),
        ]),
        ("kexec", ["-l", vmlinuz, cmdline_arg]) => {
            let cmdline = cmdline_arg
                .strip_prefix("--command-line=")
                .ok_or_else(|| format!("Unexpected kexec argument: {}", cmdline_arg))?;
            Ok(vec![
                "kexec-load".into(),
                (*vmlinuz).into(),
                cmdline.into(),
            ])
        }
        ("kexec", ["-l", vmlinuz, initrd_arg, cmdline_arg]) => {
            let initrd = initrd_arg
                .strip_prefix("--initrd=")
                .ok_or_else(|| format!("Unexpected kexec initrd argument: {}", initrd_arg))?;
            let cmdline = cmdline_arg
                .strip_prefix("--command-line=")
                .ok_or_else(|| format!("Unexpected kexec cmdline argument: {}", cmdline_arg))?;
            Ok(vec![
                "kexec-load".into(),
                (*vmlinuz).into(),
                cmdline.into(),
                "--initrd".into(),
                initrd.into(),
            ])
        }
        ("kexec", ["-e"]) => Ok(vec!["kexec-exec".into()]),
        ("sync", []) => Ok(vec!["sync".into()]),
        _ => Err(format!(
            "Command '{}' is not allowlisted for ammonite-recovery-helper",
            cmd.to_display_string()
        )),
    }
}

pub fn execute_plan(plan: &ActionPlan, dry_run: bool) -> ExecutionResult {
    let mut log = String::new();
    log.push_str(&format!("=== {} ===\n", plan.title));
    if dry_run {
        log.push_str("[DRY-RUN] No commands were executed.\n");
        for (i, cmd) in plan.commands.iter().enumerate() {
            log.push_str(&format!(
                "  {}. # {}\n     {}\n",
                i + 1,
                cmd.description,
                cmd.to_display_string()
            ));
        }
        return ExecutionResult {
            ok: true,
            dry_run: true,
            log,
        };
    }

    let is_root = current_is_root();
    for (i, cmd) in plan.commands.iter().enumerate() {
        log.push_str(&format!("$ {}\n", cmd.to_display_string()));
        let output_res = if is_root {
            Command::new(&cmd.program)
                .args(&cmd.args)
                .output()
                .map_err(|e| format!("Failed to spawn '{}': {}", cmd.program, e))
        } else {
            match planned_command_to_helper_args(cmd) {
                Ok(helper_args) => run_privileged_helper(&helper_args, true),
                Err(e) => Err(e),
            }
        };

        match output_res {
            Ok(out) => {
                if !out.stdout.is_empty() {
                    log.push_str(&String::from_utf8_lossy(&out.stdout));
                    if !log.ends_with('\n') {
                        log.push('\n');
                    }
                }
                if !out.stderr.is_empty() {
                    log.push_str(&String::from_utf8_lossy(&out.stderr));
                    if !log.ends_with('\n') {
                        log.push('\n');
                    }
                }
                if !out.status.success() {
                    log.push_str(&format!(
                        "[ERROR] Step {} ({}) exited with status {}.\n",
                        i + 1,
                        cmd.program,
                        out.status
                    ));
                    return ExecutionResult {
                        ok: false,
                        dry_run: false,
                        log,
                    };
                }
            }
            Err(e) => {
                log.push_str(&format!("[ERROR] {}\n", e));
                return ExecutionResult {
                    ok: false,
                    dry_run: false,
                    log,
                };
            }
        }
    }

    log.push_str("[OK] All steps completed.\n");
    ExecutionResult {
        ok: true,
        dry_run: false,
        log,
    }
}
