use std::env;
use std::fs;
use std::process::ExitCode;

use ammonite_recovery::discover::discover_system;
use ammonite_recovery::fixture::builtin_mock_fixture;
use ammonite_recovery::model::{DiscoveryReport, format_bytes};
use ammonite_recovery::ui::RecoveryApp;

const VERSION: &str = env!("CARGO_PKG_VERSION");

fn print_help() {
    println!(
        "ammonite-recovery {VERSION} - Universal Recovery Root & ZFS Snapshot Selector\n\
         \n\
         USAGE:\n\
           ammonite-recovery [OPTIONS]\n\
         \n\
         OPTIONS:\n\
           --list                  Print human-readable summary of detected targets and exit\n\
           --json                  Emit DiscoveryReport as pretty JSON and exit\n\
           --dry-run               Log planned commands without executing mutating actions\n\
           --mock-fixture [PATH]   Use built-in mock dataset (or load DiscoveryReport JSON from PATH)\n\
           -h, --help              Show this help message\n\
           -V, --version           Show version\n"
    );
}

fn print_summary(report: &DiscoveryReport) {
    println!("Ammonite Recovery Discovery ({})", report.generated_at);
    println!("Root privileges: {}", if report.is_root { "yes" } else { "no (read-only)" });
    if let Some(lk) = &report.live_kernel {
        println!("Live fallback kernel: {} ({})", lk.version, lk.vmlinuz);
    }
    println!("\nZFS Pools ({}):", report.zfs_pools.len());
    for p in &report.zfs_pools {
        println!(
            "  - {} [{}] {} free / {} ({})",
            p.name,
            p.health,
            p.free,
            p.size,
            if p.imported { "imported" } else { "unimported" }
        );
    }
    println!("\nZFS Boot Environments ({}):", report.zfs_boot_envs.len());
    for be in &report.zfs_boot_envs {
        println!(
            "  - {}{} (refer {}, {} snapshot(s))",
            be.dataset,
            if be.active { " [ACTIVE]" } else { "" },
            format_bytes(be.refer),
            be.snapshots.len()
        );
    }
    println!("\nLinux Roots ({}):", report.linux_roots.len());
    for r in &report.linux_roots {
        println!(
            "  - {} [{} / {}] {} ({}){}",
            r.device,
            r.fstype,
            r.container.label(),
            r.label,
            r.size,
            if r.needs_live_kernel_fallback {
                " [Live kernel fallback]"
            } else {
                ""
            }
        );
    }
    if !report.warnings.is_empty() {
        println!("\nNotes:");
        for w in &report.warnings {
            println!("  * {}", w);
        }
    }
}

fn main() -> ExitCode {
    let mut args = env::args().skip(1).peekable();
    let mut list_mode = false;
    let mut json_mode = false;
    let mut dry_run = false;
    let mut mock_mode = false;
    let mut mock_path: Option<String> = None;

    while let Some(arg) = args.next() {
        match arg.as_str() {
            "-h" | "--help" => {
                print_help();
                return ExitCode::SUCCESS;
            }
            "-V" | "--version" => {
                println!("ammonite-recovery {}", VERSION);
                return ExitCode::SUCCESS;
            }
            "--list" => list_mode = true,
            "--json" => json_mode = true,
            "--dry-run" => dry_run = true,
            "--mock-fixture" => {
                mock_mode = true;
                if let Some(next) = args.peek() {
                    if !next.starts_with('-') {
                        mock_path = args.next();
                    }
                }
            }
            other => {
                eprintln!("ammonite-recovery: unknown argument '{}'\nRun with --help for usage.", other);
                return ExitCode::from(2);
            }
        }
    }

    let report = if let Some(path) = mock_path {
        match fs::read_to_string(&path)
            .map_err(|e| format!("Failed to read {}: {}", path, e))
            .and_then(|s| {
                serde_json::from_str::<DiscoveryReport>(&s)
                    .map_err(|e| format!("Failed to parse {}: {}", path, e))
            }) {
            Ok(r) => r,
            Err(e) => {
                eprintln!("ammonite-recovery: {}", e);
                return ExitCode::FAILURE;
            }
        }
    } else if mock_mode {
        builtin_mock_fixture()
    } else {
        discover_system()
    };

    if json_mode {
        match serde_json::to_string_pretty(&report) {
            Ok(s) => {
                println!("{}", s);
                return ExitCode::SUCCESS;
            }
            Err(e) => {
                eprintln!("ammonite-recovery: JSON serialization error: {}", e);
                return ExitCode::FAILURE;
            }
        }
    }

    if list_mode {
        print_summary(&report);
        return ExitCode::SUCCESS;
    }

    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_inner_size([1240.0, 800.0])
            .with_min_inner_size([920.0, 620.0])
            .with_title("Ammonite Recovery"),
        ..Default::default()
    };

    if let Err(e) = eframe::run_native(
        "Ammonite Recovery",
        options,
        Box::new(move |_cc| Ok(Box::new(RecoveryApp::new(report, mock_mode, dry_run)))),
    ) {
        eprintln!("ammonite-recovery: failed to start GUI: {}", e);
        return ExitCode::FAILURE;
    }

    ExitCode::SUCCESS
}
