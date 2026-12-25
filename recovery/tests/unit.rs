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
    assert_eq!(roots.len(), 4);
    assert_eq!(roots[0].fstype, "ext4");
    assert_eq!(roots[0].container, ContainerKind::Direct);
    assert_eq!(roots[1].fstype, "crypto_LUKS");
    assert_eq!(roots[1].container, ContainerKind::Luks);
    assert_eq!(roots[2].fstype, "xfs");
    assert_eq!(roots[2].container, ContainerKind::Lvm);
    assert_eq!(roots[3].fstype, "btrfs");
    assert_eq!(roots[3].container, ContainerKind::MdRaid);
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
