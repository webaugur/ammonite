use crate::model::{
    ContainerKind, DiscoveryReport, EfiBootEntry, KernelImage, KernelSource, LinuxRoot,
    ZfsBootEnv, ZfsPool, ZfsSnapshot, format_epoch_utc,
};

pub fn builtin_mock_fixture() -> DiscoveryReport {
    let live_kernel = KernelImage {
        vmlinuz: "/run/initramfs/live/casper/vmlinuz".to_string(),
        initrd: Some("/run/initramfs/live/casper/initrd".to_string()),
        version: "7.0.0-56-generic (Ammonite Live ISO)".to_string(),
        source: KernelSource::LiveIsoFallback,
    };

    let local_ammonite_kernel = KernelImage {
        vmlinuz: "/boot/vmlinuz-7.0.0-56-generic".to_string(),
        initrd: Some("/boot/initrd.img-7.0.0-56-generic".to_string()),
        version: "7.0.0-56-generic".to_string(),
        source: KernelSource::LocalBoot,
    };

    let zfs_pools = vec![
        ZfsPool {
            name: "rpool".to_string(),
            health: "ONLINE".to_string(),
            size: "1.38T".to_string(),
            alloc: "342G".to_string(),
            free: "1.04T".to_string(),
            imported: true,
            altroot: None,
        },
        ZfsPool {
            name: "tank".to_string(),
            health: "ONLINE".to_string(),
            size: "3.64T".to_string(),
            alloc: "1.12T".to_string(),
            free: "2.52T".to_string(),
            imported: false,
            altroot: None,
        },
    ];

    let zfs_boot_envs = vec![
        ZfsBootEnv {
            dataset: "rpool/ROOT/ammonite".to_string(),
            pool: "rpool".to_string(),
            name: "ammonite".to_string(),
            mountpoint: "/".to_string(),
            canmount: "noauto".to_string(),
            used: 48_318_382_080,
            refer: 29_527_900_160,
            active: true,
            commandline: Some("quiet splash crashkernel=384M-:192M".to_string()),
            rootprefix: Some("root=ZFS=".to_string()),
            kernel: Some(local_ammonite_kernel),
            snapshots: vec![
                ZfsSnapshot {
                    full_name: "rpool/ROOT/ammonite@autosnap_2026-12-25_06:00:00_hourly".to_string(),
                    dataset: "rpool/ROOT/ammonite".to_string(),
                    snap_name: "autosnap_2026-12-25_06:00:00_hourly".to_string(),
                    used: 184_549_376,
                    refer: 29_527_900_160,
                    creation_epoch: 1_798_178_400,
                    creation_human: format_epoch_utc(1_798_178_400),
                },
                ZfsSnapshot {
                    full_name: "rpool/ROOT/ammonite@apt-20261225-0512-ammonite-desktop".to_string(),
                    dataset: "rpool/ROOT/ammonite".to_string(),
                    snap_name: "apt-20261225-0512-ammonite-desktop".to_string(),
                    used: 642_777_088,
                    refer: 29_410_000_000,
                    creation_epoch: 1_798_175_520,
                    creation_human: format_epoch_utc(1_798_175_520),
                },
                ZfsSnapshot {
                    full_name: "rpool/ROOT/ammonite@autosnap_2026-12-24_00:00:00_daily".to_string(),
                    dataset: "rpool/ROOT/ammonite".to_string(),
                    snap_name: "autosnap_2026-12-24_00:00:00_daily".to_string(),
                    used: 1_932_735_283,
                    refer: 28_991_029_248,
                    creation_epoch: 1_798_070_400,
                    creation_human: format_epoch_utc(1_798_070_400),
                },
                ZfsSnapshot {
                    full_name: "rpool/ROOT/ammonite@pre-kernel-7.0-upgrade".to_string(),
                    dataset: "rpool/ROOT/ammonite".to_string(),
                    snap_name: "pre-kernel-7.0-upgrade".to_string(),
                    used: 4_187_593_113,
                    refer: 27_380_416_512,
                    creation_epoch: 1_797_724_800,
                    creation_human: format_epoch_utc(1_797_724_800),
                },
            ],
        },
        ZfsBootEnv {
            dataset: "rpool/ROOT/ammonite-2026-12-18".to_string(),
            pool: "rpool".to_string(),
            name: "ammonite-2026-12-18".to_string(),
            mountpoint: "/".to_string(),
            canmount: "noauto".to_string(),
            used: 3_435_973_836,
            refer: 26_843_545_600,
            active: false,
            commandline: Some("quiet splash".to_string()),
            rootprefix: Some("root=ZFS=".to_string()),
            kernel: None,
            snapshots: vec![ZfsSnapshot {
                full_name: "rpool/ROOT/ammonite-2026-12-18@clean-baseline".to_string(),
                dataset: "rpool/ROOT/ammonite-2026-12-18".to_string(),
                snap_name: "clean-baseline".to_string(),
                used: 92_274_688,
                refer: 26_843_545_600,
                creation_epoch: 1_797_552_000,
                creation_human: format_epoch_utc(1_797_552_000),
            }],
        },
    ];

    let linux_roots = vec![
        LinuxRoot {
            id: "linux:/dev/nvme0n1p2".to_string(),
            label: "Ubuntu-Workstation".to_string(),
            device: "/dev/nvme0n1p2".to_string(),
            fstype: "ext4".to_string(),
            uuid: Some("8a4f21c0-3b1e-4d88-9c12-6e11d8a4b901".to_string()),
            size: "238.5G".to_string(),
            mountpoint: None,
            container: ContainerKind::Direct,
            backing_device: Some("/dev/nvme0n1".to_string()),
            kernel: Some(KernelImage {
                vmlinuz: "/mnt/boot/vmlinuz-6.14.0-15-generic".to_string(),
                initrd: Some("/mnt/boot/initrd.img-6.14.0-15-generic".to_string()),
                version: "6.14.0-15-generic".to_string(),
                source: KernelSource::LocalBoot,
            }),
            needs_live_kernel_fallback: false,
            notes: vec!["Local /boot kernel detected".to_string()],
        },
        LinuxRoot {
            id: "linux:/dev/sda2".to_string(),
            label: "Fedora-Btrfs-Root".to_string(),
            device: "/dev/sda2".to_string(),
            fstype: "btrfs".to_string(),
            uuid: Some("d29e74a1-7c21-4098-b5e0-19af3c80d422".to_string()),
            size: "465.2G".to_string(),
            mountpoint: None,
            container: ContainerKind::Direct,
            backing_device: Some("/dev/sda".to_string()),
            kernel: None,
            needs_live_kernel_fallback: true,
            notes: vec![
                "Local ESP / initrd missing or damaged — will boot via Live ISO kernel fallback".to_string(),
            ],
        },
        LinuxRoot {
            id: "linux:/dev/sdb2".to_string(),
            label: "Encrypted-Linux".to_string(),
            device: "/dev/sdb2".to_string(),
            fstype: "crypto_LUKS".to_string(),
            uuid: Some("f0c11a88-5a4d-4f10-81c9-943120b7e511".to_string()),
            size: "512.0G".to_string(),
            mountpoint: None,
            container: ContainerKind::Luks,
            backing_device: Some("/dev/sdb".to_string()),
            kernel: None,
            needs_live_kernel_fallback: true,
            notes: vec![
                "Encrypted LUKS container — unlock required before mounting or kexec".to_string(),
            ],
        },
        LinuxRoot {
            id: "linux:/dev/mapper/vg0-root".to_string(),
            label: "LVM-Lab-Server".to_string(),
            device: "/dev/mapper/vg0-root".to_string(),
            fstype: "xfs".to_string(),
            uuid: Some("31b4e90a-1182-47d6-a2f1-5c90822a4001".to_string()),
            size: "120.0G".to_string(),
            mountpoint: None,
            container: ContainerKind::Lvm,
            backing_device: Some("/dev/sdc2".to_string()),
            kernel: None,
            needs_live_kernel_fallback: true,
            notes: vec!["LVM logical volume on vg0".to_string()],
        },
        LinuxRoot {
            id: "linux:/dev/md0".to_string(),
            label: "RAID1-Archive".to_string(),
            device: "/dev/md0".to_string(),
            fstype: "ext4".to_string(),
            uuid: Some("5c801122-91e4-4a33-9b80-776611aa22cc".to_string()),
            size: "1.8T".to_string(),
            mountpoint: None,
            container: ContainerKind::MdRaid,
            backing_device: None,
            kernel: None,
            needs_live_kernel_fallback: true,
            notes: vec!["Linux mdraid RAID1 array".to_string()],
        },
    ];

    let efi_entries = vec![
        EfiBootEntry {
            boot_num: "Boot0004".to_string(),
            active: true,
            label: "Ammonite OS (Direct EFI UKI)".to_string(),
            target: r"HD(1,GPT,c45d0a33-706d-48af-9fc5-1950934a961e)/\EFI\Linux\ammonite-7.0.0-56.efi".to_string(),
        },
        EfiBootEntry {
            boot_num: "Boot0005".to_string(),
            active: true,
            label: "Ammonite OS Fallback UKI".to_string(),
            target: r"HD(1,GPT,c45d0a33-706d-48af-9fc5-1950934a961e)/\EFI\Linux\ammonite-fallback.efi".to_string(),
        },
    ];

    DiscoveryReport {
        generated_at: "2026-12-25 11:20 UTC (mock-fixture)".to_string(),
        is_root: false,
        live_kernel: Some(live_kernel),
        warnings: vec![
            "Mock fixture active — displaying representative ZFS, ext4, btrfs, LUKS, LVM, and mdraid recovery targets.".to_string(),
        ],
        zfs_pools,
        zfs_boot_envs,
        linux_roots,
        efi_entries,
    }
}
