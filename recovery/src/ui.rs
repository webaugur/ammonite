use eframe::egui;

use crate::commands::{
    default_mountpoint_for, execute_plan, plan_clone_snapshot, plan_export_zfs_pool,
    plan_import_zfs_pool, plan_kexec_linux_root, plan_kexec_zfs_be, plan_mount_linux_root,
    plan_mount_zfs,
};
use crate::discover::discover_system;
use crate::model::{
    ActionPlan, DiscoveryReport, KernelSource, format_bytes,
};

#[derive(Debug, Clone, PartialEq, Eq)]
enum Selection {
    ZfsBe(usize),
    /// Selected by pool name so the selection survives discovery refreshes
    /// that reorder or add pools (webaugur/ammonite#53).
    ZfsPool(String),
    LinuxRoot(usize),
}

/// Title prefixes used to recognize pool import/export plans after execution.
const IMPORT_RO_TITLE: &str = "Import ZFS Pool Read-Only: ";
const IMPORT_RW_TITLE: &str = "Import ZFS Pool Read-Write: ";
const EXPORT_TITLE: &str = "Export ZFS Pool: ";

fn pool_action_from_title(title: &str) -> Option<(String, bool)> {
    if let Some(p) = title.strip_prefix(IMPORT_RO_TITLE) {
        Some((p.to_string(), true))
    } else if let Some(p) = title.strip_prefix(IMPORT_RW_TITLE) {
        Some((p.to_string(), true))
    } else {
        title
            .strip_prefix(EXPORT_TITLE)
            .map(|p| (p.to_string(), false))
    }
}

/// Find the ZFS pool a zfs_member partition belongs to. lsblk reports the pool
/// name as the filesystem LABEL of a zfs_member.
fn pool_for_zfs_member<'a>(
    root: &crate::model::LinuxRoot,
    pools: &'a [crate::model::ZfsPool],
) -> Option<&'a crate::model::ZfsPool> {
    if root.fstype != "zfs_member" {
        return None;
    }
    pools.iter().find(|p| p.name == root.label)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum SnapSortCol {
    Name,
    Created,
    Used,
    Refer,
}

pub struct RecoveryApp {
    report: DiscoveryReport,
    mock_mode: bool,
    dry_run: bool,
    dark_mode: bool,
    selection: Option<Selection>,
    selected_snap_name: Option<String>,
    snap_sort_col: SnapSortCol,
    snap_sort_desc: bool,
    clone_target_name: String,
    clone_promote: bool,
    mount_read_write: bool,
    extra_cmdline: String,
    pending_plan: Option<ActionPlan>,
    last_error: Option<String>,
    log_text: String,
}

impl RecoveryApp {
    pub fn new(report: DiscoveryReport, mock_mode: bool, dry_run: bool) -> Self {
        let initial_sel = if !report.zfs_boot_envs.is_empty() {
            Some(Selection::ZfsBe(0))
        } else if let Some(p) = report.zfs_pools.first() {
            // Pools stay unimported on Live media, so no boot environments are
            // visible yet: land on the first pool so it can be imported (#53).
            Some(Selection::ZfsPool(p.name.clone()))
        } else if !report.linux_roots.is_empty() {
            Some(Selection::LinuxRoot(0))
        } else {
            None
        };

        let mut initial_snap = None;
        let mut initial_clone = String::new();
        if let Some(be) = report.zfs_boot_envs.first() {
            if let Some(s) = be.snapshots.first() {
                initial_snap = Some(s.full_name.clone());
                initial_clone = format!("{}-recovery", be.dataset);
            }
        }

        let mut log_text = format!(
            "Ammonite Recovery ready ({}).\nDetected {} ZFS pool(s), {} ZFS boot environment(s), {} volume(s).\n",
            report.generated_at,
            report.zfs_pools.len(),
            report.zfs_boot_envs.len(),
            report.linux_roots.len()
        );
        if dry_run {
            log_text.push_str("[DRY-RUN] Active: confirmed actions will print planned commands without mutating the system.\n");
        }
        for w in &report.warnings {
            log_text.push_str(&format!("[NOTE] {}\n", w));
        }

        Self {
            report,
            mock_mode,
            dry_run,
            dark_mode: true,
            selection: initial_sel,
            selected_snap_name: initial_snap,
            snap_sort_col: SnapSortCol::Created,
            snap_sort_desc: true,
            clone_target_name: initial_clone,
            clone_promote: false,
            mount_read_write: false,
            extra_cmdline: String::new(),
            pending_plan: None,
            last_error: None,
            log_text,
        }
    }

    fn refresh(&mut self) {
        if self.mock_mode {
            self.log_text
                .push_str("[INFO] Mock fixture active — skipped live hardware probe.\n");
            return;
        }
        self.report = discover_system();
        let keep_pool = match &self.selection {
            Some(Selection::ZfsPool(name))
                if self.report.zfs_pools.iter().any(|p| &p.name == name) =>
            {
                Some(Selection::ZfsPool(name.clone()))
            }
            _ => None,
        };
        self.selection = keep_pool.or_else(|| {
            if !self.report.zfs_boot_envs.is_empty() {
                Some(Selection::ZfsBe(0))
            } else if let Some(p) = self.report.zfs_pools.first() {
                Some(Selection::ZfsPool(p.name.clone()))
            } else if !self.report.linux_roots.is_empty() {
                Some(Selection::LinuxRoot(0))
            } else {
                None
            }
        });
        self.selected_snap_name = None;
        self.log_text.push_str(&format!(
            "[INFO] Refreshed discovery ({}): {} ZFS pool(s), {} ZFS BE(s), {} volume(s).\n",
            self.report.generated_at,
            self.report.zfs_pools.len(),
            self.report.zfs_boot_envs.len(),
            self.report.linux_roots.len()
        ));
    }

    /// Re-run discovery after a pool import/export so newly visible boot
    /// environments appear immediately (webaugur/ammonite#53). After an import,
    /// jump to the first boot environment found on that pool, if any.
    fn refresh_after_pool_action(&mut self, pool: &str, imported: bool) {
        if self.mock_mode {
            self.log_text
                .push_str("[INFO] Mock fixture active — skipped live hardware probe.\n");
            self.selection = Some(Selection::ZfsPool(pool.to_string()));
            return;
        }
        self.report = discover_system();
        self.selected_snap_name = None;
        let be_idx = if imported {
            self.report
                .zfs_boot_envs
                .iter()
                .position(|be| be.pool == pool)
        } else {
            None
        };
        if let Some(idx) = be_idx {
            let be = &self.report.zfs_boot_envs[idx];
            self.selected_snap_name = be.snapshots.first().map(|s| s.full_name.clone());
            self.clone_target_name = format!("{}-recovery", be.dataset);
            self.selection = Some(Selection::ZfsBe(idx));
        } else if self.report.zfs_pools.iter().any(|p| p.name == pool) {
            self.selection = Some(Selection::ZfsPool(pool.to_string()));
        } else {
            self.selection = None;
        }
        self.log_text.push_str(&format!(
            "[INFO] Refreshed discovery ({}): {} ZFS pool(s), {} ZFS BE(s), {} volume(s).\n",
            self.report.generated_at,
            self.report.zfs_pools.len(),
            self.report.zfs_boot_envs.len(),
            self.report.linux_roots.len()
        ));
    }

    fn badge_colors(&self) -> (egui::Color32, egui::Color32, egui::Color32) {
        if self.dark_mode {
            (
                egui::Color32::from_rgb(46, 139, 87),
                egui::Color32::from_rgb(196, 134, 34),
                egui::Color32::from_rgb(66, 110, 168),
            )
        } else {
            (
                egui::Color32::from_rgb(28, 115, 68),
                egui::Color32::from_rgb(168, 102, 12),
                egui::Color32::from_rgb(38, 86, 148),
            )
        }
    }

    fn render_top_bar(&mut self, ctx: &egui::Context) {
        let (_, amber, blue) = self.badge_colors();
        egui::TopBottomPanel::top("top_bar")
            .exact_height(50.0)
            .show(ctx, |ui| {
                ui.add_space(6.0);
                ui.horizontal(|ui| {
                    ui.heading("Ammonite Recovery");
                    ui.separator();
                    ui.label(
                        egui::RichText::new("Universal Recovery Root & ZFS Snapshot Selector")
                            .weak(),
                    );

                    ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                        if ui.button("Refresh").clicked() {
                            self.refresh();
                        }
                        let theme_lbl = if self.dark_mode { "Light" } else { "Dark" };
                        if ui.button(theme_lbl).clicked() {
                            self.dark_mode = !self.dark_mode;
                        }
                        ui.checkbox(&mut self.dry_run, "Dry-Run");
                        if self.dry_run {
                            ui.label(
                                egui::RichText::new(" DRY-RUN ")
                                    .strong()
                                    .color(egui::Color32::WHITE)
                                    .background_color(amber),
                            );
                        }
                        if self.mock_mode {
                            ui.label(
                                egui::RichText::new(" MOCK FIXTURE ")
                                    .strong()
                                    .color(egui::Color32::WHITE)
                                    .background_color(blue),
                            );
                        }
                    });
                });
            });
    }

    fn render_left_panel(&mut self, ctx: &egui::Context) {
        let (green, amber, _) = self.badge_colors();
        egui::SidePanel::left("targets_panel")
            .exact_width(340.0)
            .resizable(false)
            .show(ctx, |ui| {
                egui::ScrollArea::vertical()
                    .id_salt("targets_scroll")
                    .auto_shrink([false, false])
                    .show(ui, |ui| {
                        ui.add_space(4.0);
                        ui.label(
                            egui::RichText::new("ZFS POOLS & BOOT ENVIRONMENTS")
                                .strong()
                                .size(12.0),
                        );
                        ui.separator();

                        if self.report.zfs_pools.is_empty() && self.report.zfs_boot_envs.is_empty() {
                            ui.label(egui::RichText::new("No ZFS pools detected.").weak());
                        } else {
                            // Each pool is a selectable card (webaugur/ammonite#53).
                            let pools = self.report.zfs_pools.clone();
                            for pool in &pools {
                                let selected =
                                    self.selection == Some(Selection::ZfsPool(pool.name.clone()));
                                let mut clicked = false;
                                let resp = ui
                                    .group(|ui| {
                                        ui.set_min_width(ui.available_width());
                                        ui.horizontal(|ui| {
                                            let status_color = if pool.health == "ONLINE" {
                                                green
                                            } else {
                                                amber
                                            };
                                            let title = if selected {
                                                egui::RichText::new(&pool.name).strong()
                                            } else {
                                                egui::RichText::new(&pool.name)
                                            };
                                            if ui.selectable_label(selected, title).clicked() {
                                                clicked = true;
                                            }
                                            ui.label(
                                                egui::RichText::new(&pool.health)
                                                    .size(11.0)
                                                    .color(status_color),
                                            );
                                            let (badge, badge_color) = if pool.imported {
                                                ("imported", green)
                                            } else {
                                                ("unimported", amber)
                                            };
                                            ui.label(
                                                egui::RichText::new(format!(" {} ", badge))
                                                    .size(10.0)
                                                    .strong()
                                                    .color(egui::Color32::WHITE)
                                                    .background_color(badge_color),
                                            );
                                        });
                                        ui.horizontal(|ui| {
                                            if pool.imported {
                                                ui.label(
                                                    egui::RichText::new(format!(
                                                        "{} free / {}",
                                                        pool.free, pool.size
                                                    ))
                                                    .size(11.0)
                                                    .weak(),
                                                );
                                            } else {
                                                ui.label(
                                                    egui::RichText::new("click to import")
                                                        .size(11.0)
                                                        .italics()
                                                        .weak(),
                                                );
                                            }
                                        });
                                    })
                                    .response;
                                if clicked || resp.interact(egui::Sense::click()).clicked() {
                                    self.selection = Some(Selection::ZfsPool(pool.name.clone()));
                                    self.last_error = None;
                                }
                                ui.add_space(2.0);
                            }
                            ui.add_space(4.0);

                            for (idx, be) in self.report.zfs_boot_envs.iter().enumerate() {
                                let selected = self.selection == Some(Selection::ZfsBe(idx));
                                let resp = ui
                                    .group(|ui| {
                                        ui.set_min_width(ui.available_width());
                                        ui.horizontal(|ui| {
                                            let title = if selected {
                                                egui::RichText::new(&be.dataset).strong()
                                            } else {
                                                egui::RichText::new(&be.dataset)
                                            };
                                            if ui.selectable_label(selected, title).clicked() {
                                                self.selection = Some(Selection::ZfsBe(idx));
                                                self.selected_snap_name = be
                                                    .snapshots
                                                    .first()
                                                    .map(|s| s.full_name.clone());
                                                self.clone_target_name =
                                                    format!("{}-recovery", be.dataset);
                                                self.last_error = None;
                                            }
                                            if be.active {
                                                ui.label(
                                                    egui::RichText::new("ACTIVE")
                                                        .size(10.0)
                                                        .strong()
                                                        .color(green),
                                                );
                                            }
                                        });
                                        ui.horizontal(|ui| {
                                            ui.label(
                                                egui::RichText::new(format!(
                                                    "{} snapshot(s) • refer {}",
                                                    be.snapshots.len(),
                                                    format_bytes(be.refer)
                                                ))
                                                .size(11.0)
                                                .weak(),
                                            );
                                            if be.kernel.is_none() {
                                                ui.label(
                                                    egui::RichText::new("• Live kernel fallback")
                                                        .size(11.0)
                                                        .color(amber),
                                                );
                                            }
                                        });
                                    })
                                    .response;
                                if resp.clicked() {
                                    self.selection = Some(Selection::ZfsBe(idx));
                                }
                                ui.add_space(2.0);
                            }
                        }

                        ui.add_space(10.0);
                        ui.label(
                            egui::RichText::new("VOLUMES & LINUX ROOTS")
                                .strong()
                                .size(12.0),
                        );
                        ui.separator();

                        if self.report.linux_roots.is_empty() {
                            ui.label(egui::RichText::new("No block volumes detected.").weak());
                        } else {
                            for (idx, root) in self.report.linux_roots.iter().enumerate() {
                                let selected = self.selection == Some(Selection::LinuxRoot(idx));
                                ui.group(|ui| {
                                    ui.set_min_width(ui.available_width());
                                    ui.horizontal(|ui| {
                                        let label = format!("{}  [{}]", root.label, root.volume_badge());
                                        if ui.selectable_label(selected, label).clicked() {
                                            self.selection = Some(Selection::LinuxRoot(idx));
                                            self.last_error = None;
                                        }
                                    });
                                    ui.horizontal(|ui| {
                                        ui.label(
                                            egui::RichText::new(format!(
                                                "{} • {} • {} ({})",
                                                root.device,
                                                root.size,
                                                root.fstype,
                                                root.container.label()
                                            ))
                                            .size(11.0)
                                            .weak(),
                                        );
                                    });
                                    if root.needs_live_kernel_fallback {
                                        ui.label(
                                            egui::RichText::new("Live ISO kernel fallback")
                                                .size(11.0)
                                                .color(amber),
                                        );
                                    }
                                });
                                ui.add_space(2.0);
                            }
                        }

                        if !self.report.efi_entries.is_empty() {
                            ui.add_space(10.0);
                            ui.label(
                                egui::RichText::new("EFI BOOT ENTRIES")
                                    .strong()
                                    .size(12.0),
                            );
                            ui.separator();
                            for e in &self.report.efi_entries {
                                ui.label(
                                    egui::RichText::new(format!(
                                        "{}{} {}",
                                        e.boot_num,
                                        if e.active { "*" } else { " " },
                                        e.label
                                    ))
                                    .size(11.0)
                                    .weak(),
                                );
                            }
                        }
                    });
            });
    }

    fn render_bottom_log(&mut self, ctx: &egui::Context) {
        egui::TopBottomPanel::bottom("log_panel")
            .exact_height(155.0)
            .show(ctx, |ui| {
                ui.add_space(4.0);
                ui.horizontal(|ui| {
                    ui.label(egui::RichText::new("Command & Execution Log").strong());
                    ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                        if ui.button("Clear").clicked() {
                            self.log_text.clear();
                        }
                        if ui.button("Copy Log").clicked() {
                            ui.ctx().copy_text(self.log_text.clone());
                        }
                    });
                });
                ui.separator();
                egui::ScrollArea::vertical()
                    .id_salt("log_scroll")
                    .auto_shrink([false, false])
                    .show(ui, |ui| {
                        ui.add(
                            egui::TextEdit::multiline(&mut self.log_text)
                                .font(egui::TextStyle::Monospace)
                                .desired_width(f32::INFINITY)
                                .interactive(false),
                        );
                    });
            });
    }

    fn render_central_panel(&mut self, ctx: &egui::Context) {
        let (green, amber, _) = self.badge_colors();
        egui::CentralPanel::default().show(ctx, |ui| {
            if let Some(err) = &self.last_error {
                ui.colored_label(egui::Color32::from_rgb(220, 70, 70), format!("Error: {}", err));
                ui.separator();
            }

            match self.selection.clone() {
                Some(Selection::ZfsBe(idx)) if idx < self.report.zfs_boot_envs.len() => {
                    let be = self.report.zfs_boot_envs[idx].clone();
                    let pool_imported = self
                        .report
                        .zfs_pools
                        .iter()
                        .find(|p| p.name == be.pool)
                        .map(|p| p.imported)
                        .unwrap_or(true);

                    ui.horizontal(|ui| {
                        ui.heading(&be.dataset);
                        if be.active {
                            ui.label(
                                egui::RichText::new(" ACTIVE BE ")
                                    .strong()
                                    .color(egui::Color32::WHITE)
                                    .background_color(green),
                            );
                        }
                    });
                    ui.add_space(4.0);

                    egui::Grid::new("zfs_meta_grid")
                        .num_columns(2)
                        .spacing([18.0, 4.0])
                        .show(ui, |ui| {
                            ui.label(egui::RichText::new("Pool:").strong());
                            ui.label(format!(
                                "{} ({})",
                                be.pool,
                                if pool_imported { "imported" } else { "unimported" }
                            ));
                            ui.end_row();

                            ui.label(egui::RichText::new("Mountpoint / canmount:").strong());
                            ui.label(format!("{}  (canmount={})", be.mountpoint, be.canmount));
                            ui.end_row();

                            ui.label(egui::RichText::new("Space:").strong());
                            ui.label(format!(
                                "used {} • refer {}",
                                format_bytes(be.used),
                                format_bytes(be.refer)
                            ));
                            ui.end_row();

                            ui.label(egui::RichText::new("Kernel:").strong());
                            if let Some(k) = &be.kernel {
                                ui.label(format!("{} (local /boot)", k.version));
                            } else if let Some(lk) = &self.report.live_kernel {
                                ui.label(
                                    egui::RichText::new(format!(
                                        "{} — Live ISO kernel fallback",
                                        lk.version
                                    ))
                                    .color(amber),
                                );
                            } else {
                                ui.label(egui::RichText::new("No kernel image available").color(amber));
                            }
                            ui.end_row();

                            ui.label(egui::RichText::new("org.zfsbootmenu:commandline:").strong());
                            ui.label(
                                egui::RichText::new(
                                    be.commandline.as_deref().unwrap_or("(default: quiet splash)"),
                                )
                                .monospace(),
                            );
                            ui.end_row();
                        });

                    ui.add_space(10.0);
                    ui.horizontal(|ui| {
                        ui.label(egui::RichText::new("ZFS Snapshots").strong().size(14.0));
                        ui.label(
                            egui::RichText::new("(click column header to sort; click row to select)")
                                .size(11.0)
                                .weak(),
                        );
                    });
                    ui.separator();

                    let mut snaps = be.snapshots.clone();
                    snaps.sort_by(|a, b| {
                        let ord = match self.snap_sort_col {
                            SnapSortCol::Name => a.snap_name.cmp(&b.snap_name),
                            SnapSortCol::Created => a.creation_epoch.cmp(&b.creation_epoch),
                            SnapSortCol::Used => a.used.cmp(&b.used),
                            SnapSortCol::Refer => a.refer.cmp(&b.refer),
                        };
                        if self.snap_sort_desc { ord.reverse() } else { ord }
                    });

                    egui::ScrollArea::vertical()
                        .id_salt("snap_table_scroll")
                        .max_height(190.0)
                        .auto_shrink([false, true])
                        .show(ui, |ui| {
                            egui::Grid::new("snap_table")
                                .num_columns(4)
                                .striped(true)
                                .spacing([16.0, 5.0])
                                .show(ui, |ui| {
                                    let cols = [
                                        ("Snapshot", SnapSortCol::Name),
                                        ("Created", SnapSortCol::Created),
                                        ("Used", SnapSortCol::Used),
                                        ("Refer", SnapSortCol::Refer),
                                    ];
                                    for (title, col) in cols {
                                        let arrow = if self.snap_sort_col == col {
                                            if self.snap_sort_desc { " ▼" } else { " ▲" }
                                        } else {
                                            ""
                                        };
                                        if ui.button(format!("{}{}", title, arrow)).clicked() {
                                            if self.snap_sort_col == col {
                                                self.snap_sort_desc = !self.snap_sort_desc;
                                            } else {
                                                self.snap_sort_col = col;
                                                self.snap_sort_desc = true;
                                            }
                                        }
                                    }
                                    ui.end_row();

                                    for s in &snaps {
                                        let is_sel = self.selected_snap_name.as_deref()
                                            == Some(s.full_name.as_str());
                                        if ui
                                            .selectable_label(
                                                is_sel,
                                                egui::RichText::new(&s.snap_name).monospace(),
                                            )
                                            .clicked()
                                        {
                                            if is_sel {
                                                self.selected_snap_name = None;
                                            } else {
                                                self.selected_snap_name = Some(s.full_name.clone());
                                            }
                                        }
                                        ui.label(&s.creation_human);
                                        ui.label(format_bytes(s.used));
                                        ui.label(format_bytes(s.refer));
                                        ui.end_row();
                                    }
                                });
                        });

                    let selected_snap = self
                        .selected_snap_name
                        .as_deref()
                        .and_then(|n| be.snapshots.iter().find(|s| s.full_name == n));

                    ui.add_space(10.0);
                    ui.separator();

                    egui::Grid::new("zfs_action_opts")
                        .num_columns(2)
                        .spacing([12.0, 6.0])
                        .show(ui, |ui| {
                            ui.label("Extra kernel cmdline:");
                            ui.add(
                                egui::TextEdit::singleline(&mut self.extra_cmdline)
                                    .hint_text("e.g. systemd.unit=rescue.target")
                                    .desired_width(360.0),
                            );
                            ui.end_row();

                            ui.label("Clone target BE dataset:");
                            ui.horizontal(|ui| {
                                ui.add(
                                    egui::TextEdit::singleline(&mut self.clone_target_name)
                                        .desired_width(280.0),
                                );
                                ui.checkbox(&mut self.clone_promote, "Promote after clone");
                            });
                            ui.end_row();

                            let mount_target = selected_snap
                                .map(|s| s.full_name.as_str())
                                .unwrap_or(be.dataset.as_str());
                            let mp = default_mountpoint_for(mount_target);
                            ui.label("Mount options:");
                            ui.horizontal(|ui| {
                                if selected_snap.is_some() {
                                    ui.label("Read-Only (ZFS snapshots are always read-only)");
                                } else {
                                    ui.checkbox(
                                        &mut self.mount_read_write,
                                        "Mount Read-Write (default: Read-Only)",
                                    );
                                }
                                ui.label(egui::RichText::new(format!("→ {}", mp)).monospace().weak());
                            });
                            ui.end_row();
                        });

                    ui.add_space(8.0);
                    ui.horizontal(|ui| {
                        let boot_lbl = if selected_snap.is_some() {
                            "Boot Selected Snapshot (kexec)…"
                        } else {
                            "Boot BE (kexec)…"
                        };
                        if ui.button(egui::RichText::new(boot_lbl).strong()).clicked() {
                            match plan_kexec_zfs_be(
                                &be,
                                selected_snap,
                                self.report.live_kernel.as_ref(),
                                &self.extra_cmdline,
                            ) {
                                Ok(plan) => {
                                    self.pending_plan = Some(plan);
                                    self.last_error = None;
                                }
                                Err(e) => self.last_error = Some(e),
                            }
                        }

                        if ui
                            .add_enabled(
                                selected_snap.is_some(),
                                egui::Button::new("Clone / Restore Snapshot…"),
                            )
                            .clicked()
                        {
                            if let Some(s) = selected_snap {
                                match plan_clone_snapshot(
                                    s,
                                    &self.clone_target_name,
                                    self.clone_promote,
                                ) {
                                    Ok(plan) => {
                                        self.pending_plan = Some(plan);
                                        self.last_error = None;
                                    }
                                    Err(e) => self.last_error = Some(e),
                                }
                            }
                        }

                        let mount_target = selected_snap
                            .map(|s| s.full_name.as_str())
                            .unwrap_or(be.dataset.as_str());
                        let mount_lbl = if selected_snap.is_some() || !self.mount_read_write {
                            "Mount Read-Only…"
                        } else {
                            "Mount Read-Write…"
                        };
                        if ui.button(mount_lbl).clicked() {
                            let mp = default_mountpoint_for(mount_target);
                            match plan_mount_zfs(
                                &be.pool,
                                pool_imported,
                                mount_target,
                                &mp,
                                self.mount_read_write && selected_snap.is_none(),
                            ) {
                                Ok(plan) => {
                                    self.pending_plan = Some(plan);
                                    self.last_error = None;
                                }
                                Err(e) => self.last_error = Some(e),
                            }
                        }
                    });
                }

                Some(Selection::ZfsPool(ref pool_name))
            if self.report.zfs_pools.iter().any(|p| &p.name == pool_name) =>
        {
            let pool_name = pool_name.clone();
            let pool = self
                .report
                .zfs_pools
                .iter()
                .find(|p| p.name == pool_name)
                .cloned()
                .expect("pool presence checked in match guard");
            let pool_bes: Vec<(usize, crate::model::ZfsBootEnv)> = self
                .report
                .zfs_boot_envs
                .iter()
                .enumerate()
                .filter(|(_, be)| be.pool == pool.name)
                .map(|(i, be)| (i, be.clone()))
                .collect();

            ui.horizontal(|ui| {
                ui.heading(format!("ZFS Pool: {}", pool.name));
                let status_color = if pool.health == "ONLINE" { green } else { amber };
                ui.label(
                    egui::RichText::new(format!(" {} ", pool.health))
                        .strong()
                        .color(egui::Color32::WHITE)
                        .background_color(status_color),
                );
                let (badge, badge_color) = if pool.imported {
                    (" IMPORTED ", green)
                } else {
                    (" UNIMPORTED ", amber)
                };
                ui.label(
                    egui::RichText::new(badge)
                        .strong()
                        .color(egui::Color32::WHITE)
                        .background_color(badge_color),
                );
            });
            ui.add_space(6.0);

            let dash = |s: &str| if s.is_empty() { "-".to_string() } else { s.to_string() };
            egui::Grid::new("zfs_pool_meta_grid")
                .num_columns(2)
                .spacing([18.0, 5.0])
                .show(ui, |ui| {
                    ui.label(egui::RichText::new("Pool:").strong());
                    ui.label(egui::RichText::new(&pool.name).monospace());
                    ui.end_row();

                    ui.label(egui::RichText::new("Health:").strong());
                    ui.label(&pool.health);
                    ui.end_row();

                    ui.label(egui::RichText::new("State:").strong());
                    ui.label(if pool.imported { "imported" } else { "unimported" });
                    ui.end_row();

                    ui.label(egui::RichText::new("Size / Alloc / Free:").strong());
                    ui.label(format!(
                        "{} / {} / {}",
                        dash(&pool.size),
                        dash(&pool.alloc),
                        dash(&pool.free)
                    ));
                    ui.end_row();

                    if let Some(alt) = &pool.altroot {
                        ui.label(egui::RichText::new("Altroot:").strong());
                        ui.label(egui::RichText::new(alt).monospace());
                        ui.end_row();
                    }

                    ui.label(egui::RichText::new("Boot environments:").strong());
                    ui.label(format!("{} discovered on {}", pool_bes.len(), pool.name));
                    ui.end_row();
                });

            ui.add_space(12.0);
            ui.separator();

            if !pool.imported {
                ui.label(
                    egui::RichText::new(
                        "This pool is not imported, so its boot environments and snapshots are not visible yet.",
                    )
                    .weak(),
                );
                ui.add_space(8.0);
                ui.horizontal(|ui| {
                    if ui
                        .button(egui::RichText::new("Import Read-Only").strong())
                        .on_hover_text("zpool import -f -N -R /mnt/ammonite-recovery -o readonly=on")
                        .clicked()
                    {
                        match plan_import_zfs_pool(&pool.name, true) {
                            Ok(plan) => {
                                self.pending_plan = Some(plan);
                                self.last_error = None;
                            }
                            Err(e) => self.last_error = Some(e),
                        }
                    }
                    if ui
                        .button("Import Read-Write")
                        .on_hover_text("zpool import -f -N -R /mnt/ammonite-recovery (for rollback, repair, or clone)")
                        .clicked()
                    {
                        match plan_import_zfs_pool(&pool.name, false) {
                            Ok(plan) => {
                                self.pending_plan = Some(plan);
                                self.last_error = None;
                            }
                            Err(e) => self.last_error = Some(e),
                        }
                    }
                });
                ui.add_space(6.0);
                ui.label(
                    egui::RichText::new(
                        "Import Read-Only is safe on Live USB: -N mounts nothing, -o readonly=on writes nothing, and -f handles a Live USB hostid that differs from the installed system.",
                    )
                    .size(12.0)
                    .weak(),
                );
                ui.label(
                    egui::RichText::new(
                        "Import Read-Write is for rollback, repair, or clone operations.",
                    )
                    .size(12.0)
                    .weak(),
                );
            } else {
                ui.horizontal(|ui| {
                    if ui
                        .button("Export Pool")
                        .on_hover_text("zpool export — release the pool cleanly before reboot or kexec")
                        .clicked()
                    {
                        match plan_export_zfs_pool(&pool.name) {
                            Ok(plan) => {
                                self.pending_plan = Some(plan);
                                self.last_error = None;
                            }
                            Err(e) => self.last_error = Some(e),
                        }
                    }
                });
                ui.add_space(10.0);
                ui.label(egui::RichText::new("Boot Environments on This Pool").strong());
                if pool_bes.is_empty() {
                    ui.label(
                        egui::RichText::new("No boot environments discovered on this pool.")
                            .weak(),
                    );
                } else {
                    for (idx, be) in &pool_bes {
                        ui.horizontal(|ui| {
                            if ui.button(format!("Select {}", be.dataset)).clicked() {
                                self.selection = Some(Selection::ZfsBe(*idx));
                                self.selected_snap_name =
                                    be.snapshots.first().map(|s| s.full_name.clone());
                                self.clone_target_name = format!("{}-recovery", be.dataset);
                                self.last_error = None;
                            }
                            ui.label(
                                egui::RichText::new(format!(
                                    "{} snapshot(s)",
                                    be.snapshots.len()
                                ))
                                .size(11.0)
                                .weak(),
                            );
                        });
                    }
                }
            }
        }

        Some(Selection::LinuxRoot(idx)) if idx < self.report.linux_roots.len() => {
                    let root = self.report.linux_roots[idx].clone();
                    ui.horizontal(|ui| {
                        ui.heading(&root.label);
                        ui.label(
                            egui::RichText::new(format!(" {} ", root.volume_badge()))
                                .strong()
                                .background_color(egui::Color32::from_rgb(40, 128, 108))
                                .color(egui::Color32::WHITE),
                        );
                        ui.label(
                            egui::RichText::new(format!(" {} ", root.fstype))
                                .strong()
                                .background_color(egui::Color32::from_rgb(66, 110, 168))
                                .color(egui::Color32::WHITE),
                        );
                        if root.is_linux_bootable() && root.needs_live_kernel_fallback {
                            ui.label(
                                egui::RichText::new(" LIVE KERNEL FALLBACK ")
                                    .strong()
                                    .background_color(amber)
                                    .color(egui::Color32::WHITE),
                            );
                        }
                    });
                    ui.add_space(6.0);

                    egui::Grid::new("linux_meta_grid")
                        .num_columns(2)
                        .spacing([18.0, 5.0])
                        .show(ui, |ui| {
                            ui.label(egui::RichText::new("Device:").strong());
                            ui.label(egui::RichText::new(&root.device).monospace());
                            ui.end_row();

                            ui.label(egui::RichText::new("Container / Size:").strong());
                            ui.label(format!("{} • {}", root.container.label(), root.size));
                            ui.end_row();

                            ui.label(egui::RichText::new("UUID:").strong());
                            ui.label(
                                egui::RichText::new(root.uuid.as_deref().unwrap_or("(none)"))
                                    .monospace(),
                            );
                            ui.end_row();

                            if root.is_linux_bootable() {
                                ui.label(egui::RichText::new("Kernel:").strong());
                                if let Some(k) = &root.kernel {
                                    let src = match k.source {
                                        KernelSource::LocalBoot => "local /boot",
                                        KernelSource::LiveIsoFallback => "Live ISO fallback",
                                    };
                                    ui.label(format!("{} ({})", k.version, src));
                                } else if let Some(lk) = &self.report.live_kernel {
                                    ui.label(
                                        egui::RichText::new(format!(
                                            "{} — Live ISO kernel fallback",
                                            lk.version
                                        ))
                                        .color(amber),
                                    );
                                } else {
                                    ui.label(egui::RichText::new("No kernel image available").color(amber));
                                }
                                ui.end_row();
                            }
                        });

                    if !root.notes.is_empty() {
                        ui.add_space(6.0);
                        for note in &root.notes {
                            ui.label(egui::RichText::new(format!("• {}", note)).weak());
                        }
                    }

                    ui.add_space(12.0);
                    ui.separator();

                    let mp = default_mountpoint_for(&root.label);
                    if root.is_linux_bootable() || root.is_mountable() {
                        egui::Grid::new("linux_action_opts")
                            .num_columns(2)
                            .spacing([12.0, 6.0])
                            .show(ui, |ui| {
                                if root.is_linux_bootable() {
                                    ui.label("Extra kernel cmdline:");
                                    ui.add(
                                        egui::TextEdit::singleline(&mut self.extra_cmdline)
                                            .hint_text("e.g. systemd.unit=rescue.target")
                                            .desired_width(360.0),
                                    );
                                    ui.end_row();
                                }

                                if root.is_mountable() {
                                    ui.label("Mount options:");
                                    ui.horizontal(|ui| {
                                        if root.fstype != "iso9660" {
                                            ui.checkbox(
                                                &mut self.mount_read_write,
                                                "Mount Read-Write (default: Read-Only)",
                                            );
                                        } else {
                                            ui.label(egui::RichText::new("Read-Only (ISO 9660)").weak());
                                        }
                                        ui.label(egui::RichText::new(format!("→ {}", mp)).monospace().weak());
                                    });
                                    ui.end_row();
                                }
                            });

                        ui.add_space(10.0);
                        ui.horizontal(|ui| {
                            if root.is_linux_bootable()
                                && ui.button(egui::RichText::new("Boot Root (kexec)…").strong()).clicked()
                            {
                                match plan_kexec_linux_root(
                                    &root,
                                    self.report.live_kernel.as_ref(),
                                    &self.extra_cmdline,
                                ) {
                                    Ok(plan) => {
                                        self.pending_plan = Some(plan);
                                        self.last_error = None;
                                    }
                                    Err(e) => self.last_error = Some(e),
                                }
                            }

                            if root.is_mountable() {
                                let eff_rw = self.mount_read_write && root.fstype != "iso9660";
                                let mount_lbl = if eff_rw {
                                    "Mount Read-Write…"
                                } else {
                                    "Mount Read-Only…"
                                };
                                if ui.button(mount_lbl).clicked() {
                                    match plan_mount_linux_root(&root, &mp, eff_rw) {
                                        Ok(plan) => {
                                            self.pending_plan = Some(plan);
                                            self.last_error = None;
                                        }
                                        Err(e) => self.last_error = Some(e),
                                    }
                                }
                            }
                        });
                    } else {
                        let member_pool = pool_for_zfs_member(&root, &self.report.zfs_pools)
                            .map(|p| p.name.clone());
                        if let Some(pool_name) = member_pool {
                            ui.label(
                                egui::RichText::new(format!(
                                    "This partition is a member of ZFS pool {}.",
                                    pool_name
                                ))
                                .weak(),
                            );
                            ui.add_space(6.0);
                            if ui
                                .button(egui::RichText::new(format!("Select {} Pool", pool_name)).strong())
                                .clicked()
                            {
                                self.selection = Some(Selection::ZfsPool(pool_name));
                                self.last_error = None;
                            }
                        } else {
                            ui.label(
                                egui::RichText::new(
                                    "This partition is a pool/array member — select its ZFS pool above to import or mount datasets.",
                                )
                                .weak(),
                            );
                        }
                    }
                }

                _ => {
                    ui.centered_and_justified(|ui| {
                        ui.label("Select a ZFS pool, ZFS boot environment, or volume on the left.");
                    });
                }
            }
        });
    }

    fn render_confirmation_modal(&mut self, ctx: &egui::Context) {
        let Some(plan) = self.pending_plan.clone() else {
            return;
        };
        let (_, amber, _) = self.badge_colors();
        let mut close_modal = false;
        let mut run_now = false;

        egui::Window::new("Confirm Recovery Action")
            .collapsible(false)
            .resizable(false)
            .anchor(egui::Align2::CENTER_CENTER, [0.0, 0.0])
            .min_width(620.0)
            .show(ctx, |ui| {
                ui.heading(&plan.title);
                ui.label(&plan.summary);
                ui.add_space(6.0);

                if self.dry_run {
                    ui.label(
                        egui::RichText::new("DRY-RUN MODE: Commands will only be logged, not executed.")
                            .strong()
                            .color(amber),
                    );
                } else if plan.dangerous {
                    ui.label(
                        egui::RichText::new("WARNING: Live execution is armed. Verify every command below before confirming.")
                            .strong()
                            .color(egui::Color32::from_rgb(220, 75, 75)),
                    );
                }

                if let Some(ki) = &plan.kernel_info {
                    ui.add_space(6.0);
                    ui.label(egui::RichText::new("Kernel & Initrd:").strong());
                    ui.label(egui::RichText::new(ki).monospace());
                }
                if let Some(cl) = &plan.cmdline {
                    ui.add_space(4.0);
                    ui.label(egui::RichText::new("Kernel Command Line:").strong());
                    ui.label(egui::RichText::new(cl).monospace());
                }

                ui.add_space(8.0);
                ui.label(egui::RichText::new("Exact Commands:").strong());
                egui::Frame::group(ui.style()).show(ui, |ui| {
                    for (i, cmd) in plan.commands.iter().enumerate() {
                        ui.label(
                            egui::RichText::new(format!("{}. {}", i + 1, cmd.to_display_string()))
                                .monospace(),
                        );
                    }
                });

                ui.add_space(10.0);
                ui.horizontal(|ui| {
                    if ui.button("Cancel").clicked() {
                        close_modal = true;
                    }
                    let confirm_lbl = if self.dry_run {
                        "Confirm (Dry-Run)"
                    } else {
                        "Confirm & Execute"
                    };
                    if ui.button(egui::RichText::new(confirm_lbl).strong()).clicked() {
                        run_now = true;
                        close_modal = true;
                    }
                });
            });

        if run_now {
            let result = execute_plan(&plan, self.dry_run);
            self.log_text.push_str(&result.log);
            if result.ok && !result.dry_run {
                if let Some((pool, imported)) = pool_action_from_title(&plan.title) {
                    self.refresh_after_pool_action(&pool, imported);
                }
            }
        }
        if close_modal {
            self.pending_plan = None;
        }
    }
}

impl eframe::App for RecoveryApp {
    fn update(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        if self.dark_mode {
            ctx.set_visuals(egui::Visuals::dark());
        } else {
            ctx.set_visuals(egui::Visuals::light());
        }

        self.render_top_bar(ctx);
        self.render_bottom_log(ctx);
        self.render_left_panel(ctx);
        self.render_central_panel(ctx);
        self.render_confirmation_modal(ctx);
    }
}
