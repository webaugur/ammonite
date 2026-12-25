use ammonite_recovery::commands::{
    default_mountpoint_for, execute_plan, plan_clone_snapshot, plan_kexec_linux_root,
    plan_kexec_zfs_be, plan_mount_linux_root, plan_mount_zfs,
};
use ammonite_recovery::discover::{
    parse_efibootmgr, parse_lsblk_json, parse_zfs_list, parse_zpool_import_probe, parse_zpool_list,
};
use ammonite_recovery::fixture::builtin_mock_fixture;
use ammonite_recovery::model::{ContainerKind, KernelSource};
use ammonite_recovery::validate::{
    validate_cmdline_fragment, validate_device_path, validate_mountpoint, validate_uuid,
    validate_zfs_dataset, validate_zfs_pool_name, validate_zfs_snapshot,
};

#[test]
fn test_parse_lsblk_json_variants() {
    let sample = r#"{
        "blockdevices": [
            {
                "name": "nvme0n1",
                "path": "/dev/nvme0n1",
                "type": "disk",
                "size": "500G",
                "children": [
                    {
                        "name": "nvme0n1p1",
                        "path": "/dev/nvme0n1p1",
                        "fstype": "vfat",
                        "uuid": "53DC-4D24",
                        "size": "4G",
                        "type": "part"
                    },
                    {
                        "name": "nvme0n1p2",
                        "path": "/dev/nvme0n1p2",
                        "fstype": "ext4",
                        "uuid": "11111111-2222-3333-4444-555555555555",
                        "label": "Workstation",
                        "size": "200G",
                        "type": "part",
                        "pkname": "nvme0n1"
                    },
                    {
                        "name": "nvme0n1p3",
                        "path": "/dev/nvme0n1p3",
                        "fstype": "crypto_LUKS",
                        "uuid": "aaaa-bbbb",
                        "size": "250G",
                        "type": "part",
                        "children": [
                            {
                                "name": "vg0-root",
                                "path": "/dev/mapper/vg0-root",
                                "fstype": "xfs",
                                "uuid": "cccc-dddd",
                                "size": "100G",
                                "type": "lvm"
                            }
                        ]
                    }
                ]
            },
            {
                "name": "md0",
                "path": "/dev/md0",
                "fstype": "btrfs",
                "uuid": "eeee-ffff",
                "label": "RaidRoot",
                "size": "1T",
                "type": "raid1"
            }
        ]
    }"#;

    let roots = parse_lsblk_json(sample).expect("parse lsblk");
    assert_eq!(roots.len(), 5);
    assert_eq!(roots[0].fstype, "vfat");
    assert_eq!(roots[0].container, ContainerKind::Direct);
    assert!(!roots[0].is_linux_bootable());
    assert!(roots[0].is_mountable());
    assert_eq!(roots[1].fstype, "ext4");
    assert_eq!(roots[1].container, ContainerKind::Direct);
    assert_eq!(roots[2].fstype, "crypto_LUKS");
    assert_eq!(roots[2].container, ContainerKind::Luks);
    assert_eq!(roots[3].fstype, "xfs");
    assert_eq!(roots[3].container, ContainerKind::Lvm);
    assert_eq!(roots[4].fstype, "btrfs");
    assert_eq!(roots[4].container, ContainerKind::MdRaid);
}

#[test]
fn test_parse_zfs_and_zpool() {
    let zpool_txt = "rpool	ONLINE	1.38T	342G	1.04T	-
";
    let pools = parse_zpool_list(zpool_txt);
    assert_eq!(pools.len(), 1);
    assert_eq!(pools[0].name, "rpool");
    assert!(pools[0].imported);

    let import_txt = "   pool: tank
     id: 12345
  state: ONLINE
";
    let unimported = parse_zpool_import_probe(import_txt);
    assert_eq!(unimported.len(), 1);
    assert_eq!(unimported[0].name, "tank");
    assert!(!unimported[0].imported);

    let zfs_txt = concat!(
        "rpool/ROOT/ammonite	filesystem	40000000	30000000	/	noauto	1798000000	quiet splash	root=ZFS=	on
",
        "rpool/ROOT/ammonite@snap1	snapshot	1000000	30000000	-	-	1798100000	-	-	-
",
        "rpool/ROOT/ammonite@snap2	snapshot	2000000	30000000	-	-	1798200000	-	-	-
",
        "rpool/home	filesystem	50000000	50000000	/home	on	1798000000	-	-	-
"
    );
    let bes = parse_zfs_list(zfs_txt);
    assert_eq!(bes.len(), 1);
    assert_eq!(bes[0].dataset, "rpool/ROOT/ammonite");
    assert!(bes[0].active);
    assert_eq!(bes[0].commandline.as_deref(), Some("quiet splash"));
    assert_eq!(bes[0].snapshots.len(), 2);
    // Newest snapshot first
    assert_eq!(bes[0].snapshots[0].snap_name, "snap2");
}

#[test]
fn test_parse_efibootmgr() {
    let txt = r#"BootCurrent: 0004
Boot0004* Ammonite OS	HD(1,GPT,abc)/\EFI\Linux\ammonite.efi
Boot0005  Fallback	HD(1,GPT,abc)/\EFI\Linux\fallback.efi
"#;
    let entries = parse_efibootmgr(txt);
    assert_eq!(entries.len(), 2);
    assert!(entries[0].active);
    assert_eq!(entries[0].boot_num, "Boot0004");
    assert!(!entries[1].active);
}

#[test]
fn test_validation_rejects_injection_and_traversal() {
    assert!(validate_zfs_pool_name("rpool").is_ok());
    assert!(validate_zfs_pool_name("-bad").is_err());
    assert!(validate_zfs_pool_name("rpool;rm -rf /").is_err());

    assert!(validate_zfs_dataset("rpool/ROOT/ammonite-2026").is_ok());
    assert!(validate_zfs_dataset("rpool/ROOT/../etc").is_err());
    assert!(validate_zfs_dataset("rpool/ROOT/a b").is_err());
    assert!(validate_zfs_dataset("rpool/ROOT/a@snap").is_err());
    assert!(validate_zfs_dataset("").is_err());

    assert!(validate_zfs_snapshot("rpool/ROOT/ammonite@snap_1").is_ok());
    assert!(validate_zfs_snapshot("rpool/ROOT/ammonite").is_err());
    assert!(validate_zfs_snapshot("rpool/ROOT/ammonite@a@b").is_err());
    assert!(validate_zfs_snapshot("rpool/ROOT/ammonite@-bad").is_err());

    assert!(validate_device_path("/dev/nvme0n1p2").is_ok());
    assert!(validate_device_path("/etc/passwd").is_err());
    assert!(validate_device_path("/dev/../etc/shadow").is_err());

    assert!(validate_uuid("8a4f21c0-3b1e-4d88-9c12-6e11d8a4b901").is_ok());
    assert!(validate_uuid("-flag").is_err());
    assert!(validate_uuid("abc;id").is_err());

    assert!(validate_mountpoint("/mnt/ammonite-recovery/rpool_ROOT").is_ok());
    assert!(validate_mountpoint("/mnt/other").is_err());
    assert!(validate_mountpoint("/mnt/ammonite-recovery/../etc").is_err());

    assert!(validate_cmdline_fragment("systemd.unit=rescue.target").is_ok());
    assert!(validate_cmdline_fragment("foo; reboot").is_err());
}

#[test]
fn test_command_builders_and_dry_run() {
    let report = builtin_mock_fixture();
    let live = report.live_kernel.as_ref();

    // 1. ZFS BE kexec (local kernel)
    let be0 = &report.zfs_boot_envs[0];
    let plan = plan_kexec_zfs_be(be0, None, live, "").expect("zfs be kexec");
    assert_eq!(plan.commands[0].program, "kexec");
    assert!(plan.cmdline.as_deref().unwrap().contains("root=ZFS=rpool/ROOT/ammonite"));
    let exec = execute_plan(&plan, true);
    assert!(exec.ok && exec.dry_run);
    assert!(exec.log.contains("[DRY-RUN]"));

    // 2. ZFS snapshot kexec (uses Live ISO kernel fallback on be1)
    let be1 = &report.zfs_boot_envs[1];
    let snap = &be1.snapshots[0];
    let plan_snap = plan_kexec_zfs_be(be1, Some(snap), live, "single").expect("zfs snap kexec");
    assert!(plan_snap.kernel_info.as_deref().unwrap().contains("Live ISO kernel fallback"));
    assert!(plan_snap.cmdline.as_deref().unwrap().contains("root=ZFS=rpool/ROOT/ammonite-2026-12-18@clean-baseline ro"));
    assert!(plan_snap.cmdline.as_deref().unwrap().ends_with("single"));

    // 3. Linux root kexec (ext4 UUID + btrfs Live ISO fallback)
    let ext4_root = &report.linux_roots[0];
    let plan_ext4 = plan_kexec_linux_root(ext4_root, live, "").expect("ext4 kexec");
    assert!(plan_ext4.cmdline.as_deref().unwrap().contains("root=UUID=8a4f21c0-3b1e-4d88-9c12-6e11d8a4b901"));

    let btrfs_root = &report.linux_roots[1];
    assert!(btrfs_root.needs_live_kernel_fallback);
    let plan_btrfs = plan_kexec_linux_root(btrfs_root, live, "").expect("btrfs kexec");
    assert_eq!(live.unwrap().source, KernelSource::LiveIsoFallback);
    assert!(plan_btrfs.kernel_info.as_deref().unwrap().contains("Live ISO kernel fallback"));

    // 4. Clone + Promote snapshot
    let clone_plan = plan_clone_snapshot(&be0.snapshots[0], "rpool/ROOT/ammonite-recovery", true)
        .expect("clone plan");
    assert_eq!(clone_plan.commands.len(), 3);
    assert_eq!(clone_plan.commands[0].program, "zfs");
    assert_eq!(clone_plan.commands[1].args, vec!["promote", "rpool/ROOT/ammonite-recovery"]);

    // 5. Mount ZFS (RO default vs RW) and LUKS root
    let mp = default_mountpoint_for(&be0.dataset);
    let mount_ro = plan_mount_zfs("tank", false, "tank/ROOT/sys", &mp, false).expect("mount ro");
    assert_eq!(mount_ro.commands[0].program, "zpool");
    assert!(mount_ro.commands[0].args.contains(&"readonly=on".to_string()));
    assert!(mount_ro.commands[2].args.contains(&"ro,zfsutil".to_string()));

    let luks_root = &report.linux_roots[2];
    let luks_mp = default_mountpoint_for(&luks_root.label);
    let mount_luks = plan_mount_linux_root(luks_root, &luks_mp, false).expect("luks mount");
    assert_eq!(mount_luks.commands[0].program, "cryptsetup");
    assert!(mount_luks.commands[0].args.contains(&"--readonly".to_string()));
}

#[test]
fn widened_lsblk_volumes_and_badges() {
    let sample = r#"{
        "blockdevices": [
            {
                "name": "sdd",
                "path": "/dev/sdd",
                "type": "disk",
                "size": "1.5T",
                "children": [
                    {
                        "name": "sdd1",
                        "path": "/dev/sdd1",
                        "fstype": "vfat",
                        "uuid": "53DC-4D24",
                        "label": "EFI",
                        "partlabel": "EFI System Partition",
                        "size": "4G",
                        "type": "part",
                        "pkname": "sdd"
                    },
                    {
                        "name": "sdd4",
                        "path": "/dev/sdd4",
                        "fstype": "zfs_member",
                        "uuid": "111122223333",
                        "label": "rpool",
                        "size": "1.4T",
                        "type": "part",
                        "pkname": "sdd"
                    }
                ]
            },
            {
                "name": "sde",
                "path": "/dev/sde",
                "type": "disk",
                "size": "120G",
                "children": [
                    {
                        "name": "sde1",
                        "path": "/dev/sde1",
                        "fstype": "ntfs",
                        "uuid": "AABBCCDD",
                        "label": "Windows",
                        "size": "80G",
                        "type": "part",
                        "pkname": "sde"
                    },
                    {
                        "name": "sde2",
                        "path": "/dev/sde2",
                        "fstype": "vfat",
                        "uuid": "1234-5678",
                        "label": "DOSBOOT",
                        "size": "4G",
                        "type": "part",
                        "pkname": "sde"
                    },
                    {
                        "name": "sde3",
                        "path": "/dev/sde3",
                        "fstype": "exfat",
                        "uuid": "9999-AAAA",
                        "label": "Transfer",
                        "size": "32G",
                        "type": "part",
                        "pkname": "sde"
                    },
                    {
                        "name": "sde4",
                        "path": "/dev/sde4",
                        "fstype": "iso9660",
                        "uuid": "2026-12-25",
                        "label": "AMMONITE_2604",
                        "size": "1.8G",
                        "type": "part",
                        "pkname": "sde"
                    }
                ]
            }
        ]
    }"#;

    let vols = parse_lsblk_json(sample).expect("parse widened lsblk");
    assert_eq!(vols.len(), 6);

    assert_eq!(vols[0].volume_badge(), "EFI / FAT");
    assert!(!vols[0].is_linux_bootable());
    assert!(vols[0].is_mountable());
    assert!(!vols[0].needs_live_kernel_fallback);

    assert_eq!(vols[1].volume_badge(), "ZFS member");
    assert!(!vols[1].is_linux_bootable());
    assert!(!vols[1].is_mountable());

    assert_eq!(vols[2].volume_badge(), "Windows / NTFS");
    assert!(vols[2].is_mountable());

    assert_eq!(vols[3].volume_badge(), "FAT / DOS");
    assert_eq!(vols[4].volume_badge(), "exFAT");
    assert_eq!(vols[5].volume_badge(), "ISO / Optical");

    // Non-Linux volumes reject kexec cleanly
    let report = builtin_mock_fixture();
    let live = report.live_kernel.as_ref();
    assert!(plan_kexec_linux_root(&vols[0], live, "").is_err());
    assert!(plan_kexec_linux_root(&vols[1], live, "").is_err());
    assert!(plan_kexec_linux_root(&vols[2], live, "").is_err());

    // ZFS member rejects direct mount; ISO 9660 forces read-only mount
    let mp = default_mountpoint_for("testvol");
    assert!(plan_mount_linux_root(&vols[1], &mp, false).is_err());
    let iso_plan = plan_mount_linux_root(&vols[5], &mp, true).expect("iso9660 mount");
    assert!(!iso_plan.dangerous);
    assert!(iso_plan.commands.last().unwrap().args.contains(&"ro".to_string()));
}

#[test]
fn helper_arg_translation_and_validators() {
    use ammonite_recovery::commands::planned_command_to_helper_args;
    use ammonite_recovery::validate::{validate_kernel_path, validate_luks_mapper_name};

    assert!(validate_luks_mapper_name("ammonite-luks-Fedora_Root").is_ok());
    assert!(validate_luks_mapper_name("arbitrary-name").is_err());
    assert!(validate_luks_mapper_name("ammonite-luks-bad/name").is_err());

    assert!(validate_kernel_path("/boot/vmlinuz-7.0.0-56-generic").is_ok());
    assert!(validate_kernel_path("relative/vmlinuz").is_err());
    assert!(validate_kernel_path("/boot/../etc/shadow").is_err());

    let report = builtin_mock_fixture();
    let live = report.live_kernel.as_ref();
    let be0 = &report.zfs_boot_envs[0];

    let plans = vec![
        plan_kexec_zfs_be(be0, None, live, "").unwrap(),
        plan_kexec_linux_root(&report.linux_roots[0], live, "").unwrap(),
        plan_clone_snapshot(&be0.snapshots[0], "rpool/ROOT/ammonite-recovery", true).unwrap(),
        plan_mount_zfs("tank", false, "tank/ROOT/sys", &default_mountpoint_for("tank"), false).unwrap(),
        plan_mount_linux_root(&report.linux_roots[2], &default_mountpoint_for("luks"), false).unwrap(),
    ];

    for plan in &plans {
        for cmd in &plan.commands {
            let hargs = planned_command_to_helper_args(cmd)
                .unwrap_or_else(|e| panic!("failed to map '{}': {}", cmd.to_display_string(), e));
            assert!(!hargs.is_empty());
        }
    }
}

#[test]
fn zfs_pool_import_export_plans_and_helper_translation() {
    use ammonite_recovery::commands::{
        plan_export_zfs_pool, plan_import_zfs_pool, planned_command_to_helper_args,
    };
    use ammonite_recovery::model::PlannedCommand;

    // Read-only import: -f -N -R /mnt/ammonite-recovery -o readonly=on <pool>
    let ro = plan_import_zfs_pool("rpool", true).expect("ro import plan");
    assert_eq!(ro.title, "Import ZFS Pool Read-Only: rpool");
    assert!(!ro.dangerous);
    assert_eq!(ro.commands.len(), 1);
    assert_eq!(ro.commands[0].program, "zpool");
    assert_eq!(
        ro.commands[0].args,
        vec![
            "import",
            "-f",
            "-N",
            "-R",
            "/mnt/ammonite-recovery",
            "-o",
            "readonly=on",
            "rpool"
        ]
    );
    assert_eq!(
        planned_command_to_helper_args(&ro.commands[0]).unwrap(),
        vec!["zpool-import", "-f", "rpool", "--readonly"]
    );
    let dry = execute_plan(&ro, true);
    assert!(dry.ok && dry.dry_run);
    assert!(dry.log.contains("[DRY-RUN]"));
    assert!(dry
        .log
        .contains("zpool import -f -N -R /mnt/ammonite-recovery -o readonly=on rpool"));

    // Read-write import: -f -N -R /mnt/ammonite-recovery <pool>
    let rw = plan_import_zfs_pool("rpool", false).expect("rw import plan");
    assert_eq!(rw.title, "Import ZFS Pool Read-Write: rpool");
    assert!(rw.dangerous);
    assert_eq!(
        rw.commands[0].args,
        vec!["import", "-f", "-N", "-R", "/mnt/ammonite-recovery", "rpool"]
    );
    assert!(!rw.commands[0].args.contains(&"readonly=on".to_string()));
    assert_eq!(
        planned_command_to_helper_args(&rw.commands[0]).unwrap(),
        vec!["zpool-import", "-f", "rpool"]
    );

    // Export
    let ex = plan_export_zfs_pool("Library").expect("export plan");
    assert_eq!(ex.title, "Export ZFS Pool: Library");
    assert_eq!(ex.commands[0].program, "zpool");
    assert_eq!(ex.commands[0].args, vec!["export", "Library"]);
    assert_eq!(
        planned_command_to_helper_args(&ex.commands[0]).unwrap(),
        vec!["zpool-export", "Library"]
    );
    let dry_ex = execute_plan(&ex, true);
    assert!(dry_ex.ok && dry_ex.dry_run);
    assert!(dry_ex.log.contains("zpool export Library"));

    // Legacy import forms (without -f) still translate for mount plans
    let legacy = PlannedCommand::new(
        "zpool",
        vec![
            "import".into(),
            "-N".into(),
            "-R".into(),
            "/mnt/ammonite-recovery".into(),
            "tank".into(),
        ],
        "legacy import",
    );
    assert_eq!(
        planned_command_to_helper_args(&legacy).unwrap(),
        vec!["zpool-import", "tank"]
    );

    // Strict pool-name validation
    for bad in ["", "-f", "1pool", "rpool/ROOT", "rpool;reboot", "../rpool", "r pool"] {
        assert!(plan_import_zfs_pool(bad, true).is_err(), "accepted {:?}", bad);
        assert!(plan_import_zfs_pool(bad, false).is_err(), "accepted {:?}", bad);
        assert!(plan_export_zfs_pool(bad).is_err(), "accepted {:?}", bad);
    }
}
