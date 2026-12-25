// Ammonite Dumper: top-bar menu that saves diagnostic bundles for the focused
// window (process snapshot, open files, window screenshot, live core dump,
// SIGABRT core dump) and for the compositor/GPU, via /usr/bin/ammonite-dump.
// SPDX-License-Identifier: GPL-3.0-or-later

import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';

const DUMP_BIN = '/usr/bin/ammonite-dump';
const ROLE = 'ammonite-dumper';

Gio._promisify(Shell.Screenshot.prototype, 'screenshot_window', 'screenshot_window_finish');
Gio._promisify(Gio.OutputStream.prototype, 'close_async', 'close_finish');
Gio._promisify(Gio.Subprocess.prototype, 'communicate_utf8_async', 'communicate_utf8_finish');

function notify(title, body) {
    Main.notify('Dumper: ' + title, body ?? '');
}

const BACKGROUND_SUBCOMMANDS = new Set(['snapshot', 'files', 'gcore', 'gpu-shell', 'shell-abort']);

async function execSubprocess(argv) {
    const proc = Gio.Subprocess.new(
        argv,
        Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE);
    const [stdout, stderr] = await proc.communicate_utf8_async(null, null);
    return [proc.get_successful(), (stdout ?? '').trim(), (stderr ?? '').trim()];
}

// Run ammonite-dump; resolves to [ok, stdout, stderr].
// Heavy capture subcommands run in background.slice via systemd-run when available,
// falling back cleanly to running DUMP_BIN directly.
async function runDump(args) {
    const strArgs = args.map(a => String(a));
    const directArgv = [DUMP_BIN, ...strArgs];
    if (BACKGROUND_SUBCOMMANDS.has(strArgs[0])) {
        const sdRun = GLib.find_program_in_path('systemd-run');
        if (sdRun) {
            try {
                const [ok, out, err] = await execSubprocess([
                    sdRun, '--user', '--scope', '--quiet', '--collect',
                    '--slice=background.slice', '--', ...directArgv,
                ]);
                if (ok || !/Failed to (connect to bus|start transient scope)|systemd-run/i.test(err))
                    return [ok, out, err];
            } catch (_e) {
                // fall through to direct invocation
            }
        }
    }
    try {
        return await execSubprocess(directArgv);
    } catch (e) {
        return [false, '', String(e.message)];
    }
}

function findTerminal() {
    for (const t of ['ptyxis', 'gnome-terminal', 'kgx', 'x-terminal-emulator']) {
        if (GLib.find_program_in_path(t))
            return t;
    }
    return null;
}

const DumperIndicator = GObject.registerClass(
class DumperIndicator extends PanelMenu.Button {
    _init() {
        super._init(0.0, 'Ammonite Dumper', false);
        this.add_child(new St.Icon({
            icon_name: 'applications-engineering-symbolic',
            fallback_icon_name: 'utilities-system-monitor-symbolic',
            style_class: 'system-status-icon',
        }));

        this._target = null; // {win, pid, app, shell}

        // Live focused-window header
        this._header = new PopupMenu.PopupMenuItem('', {reactive: false, can_focus: false});
        this._header.label.add_style_class_name('ammonite-dumper-header');
        this._header.label.clutter_text.line_wrap = true;
        this.menu.addMenuItem(this._header);
        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem('Focused window'));

        this._windowItems = [];
        this._windowItems.push(this._addAction('Process Snapshot (maps, fds, threads)',
            () => this._runForTarget('snapshot', 'Process snapshot')));
        this._windowItems.push(this._addAction('Open Files & Sockets',
            () => this._runForTarget('files', 'Open files & sockets')));
        this._shotItem = this._addAction('Screenshot Focused Window',
            () => this._screenshotTarget());
        this._windowItems.push(this._shotItem);
        this._windowItems.push(this._addAction('Live Core Dump (keep running)',
            () => this._runForTarget('gcore', 'Live core dump')));
        this._windowItems.push(this._addAction('Crash & Core Dump (SIGABRT)',
            () => this._runForTarget('abort', 'Crash & core dump')));

        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem('System & compositor'));
        this._addAction('GPU / Display / Shell Snapshot',
            () => this._runSimple(['gpu-shell']));
        this._addAction('Recent Core Dumps', () => this._recentCores());

        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
        this._session = new PopupMenu.PopupSubMenuMenuItem('Session');
        const shellAbort = new PopupMenu.PopupMenuItem('Snapshot + Abort gnome-shell (ends session)');
        shellAbort.connect('activate', () => this._confirmShellAbort());
        this._session.menu.addMenuItem(shellAbort);
        this.menu.addMenuItem(this._session);

        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
        this._addAction('Open ~/Dumps Folder', () => this._runSimple(['open-dir']));

        this._openId = this.menu.connect('open-state-changed', (_menu, open) => {
            if (open) {
                this._clearConfirm();
                this._refreshHeader();
            }
        });
    }

    _addAction(label, fn) {
        const item = new PopupMenu.PopupMenuItem(label);
        item.connect('activate', fn);
        this.menu.addMenuItem(item);
        return item;
    }

    _captureTarget() {
        const win = global.display.focus_window;
        if (!win)
            return null;
        let pid = 0;
        try {
            pid = win.get_pid() ?? 0;
        } catch (_e) {
            pid = 0;
        }
        const app = win.get_wm_class() || win.get_title() || 'window';
        let shell = false;
        try {
            shell = (win.get_wm_class() ?? '').toLowerCase() === 'gnome-shell' ||
                win.get_window_type() === Meta.WindowType.DESKTOP;
        } catch (_e) {
            shell = false;
        }
        return {win, pid, app, shell};
    }

    _refreshHeader() {
        const t = this._captureTarget();
        this._target = t;
        const usable = !!t && t.pid > 0;
        for (const item of this._windowItems)
            item.setSensitive(item === this._shotItem ? !!t : usable);

        if (!t) {
            this._header.label.text = 'No focused window';
            return;
        }
        let kind = 'unknown client';
        try {
            kind = t.win.get_client_type() === Meta.WindowClientType.X11 ? 'XWayland' : 'Wayland';
        } catch (_e) {
        }
        let geom = '';
        try {
            const r = t.win.get_frame_rect();
            geom = r.width + 'x' + r.height + ' @ ' + r.x + ',' + r.y;
        } catch (_e) {
        }
        const pidText = t.pid > 0 ? 'PID ' + t.pid : 'PID unavailable (sandboxed/remote)';
        const base = t.app + '  ·  ' + pidText + '  ·  ' + kind + (geom ? '  ·  ' + geom : '');
        this._header.label.text = base;
        if (t.pid > 0) {
            runDump(['info', t.pid]).then(([ok, out]) => {
                if (!ok || this._target !== t)
                    return;
                const parts = out.split('\t');
                const kib = parseInt(parts[1], 10);
                const slice = parts[2] && parts[2] !== '-' ? parts[2] : '';
                const ni = parts[3] && parts[3] !== '-' ? parts[3] : '';
                let text = kib > 0
                    ? base + '  ·  RSS ' + (kib / 1024).toFixed(1) + ' MiB'
                    : base;
                if (slice || ni) {
                    const tier = [slice ? 'Slice: ' + slice : '', ni ? 'nice ' + ni : '']
                        .filter(Boolean).join('  ·  ');
                    text += '\n' + tier;
                }
                this._header.label.text = text;
            });
        }
    }

    async _runForTarget(sub, title) {
        const t = this._target;
        if (!t || t.pid <= 0) {
            notify(title, 'No focused window with a known PID.');
            return;
        }
        if (sub === 'abort' && t.shell) {
            notify(title, 'Refusing to abort gnome-shell from a window action.');
            return;
        }
        const [ok, out, err] = await runDump([sub, t.pid]);
        if (!ok && err)
            console.log('ammonite-dumper: ' + sub + ' ' + t.pid + ': ' + err + ' ' + out);
    }

    async _runSimple(args) {
        const [ok, out, err] = await runDump(args);
        if (!ok)
            console.log('ammonite-dumper: ' + args.join(' ') + ' failed: ' + err + ' ' + out);
    }

    async _screenshotTarget() {
        const t = this._target ?? this._captureTarget();
        if (!t) {
            notify('Screenshot', 'No focused window.');
            return;
        }
        const [ok, dir, err] = await runDump(['screenshot-dir', t.pid > 0 ? t.pid : 0]);
        if (!ok || !dir) {
            notify('Screenshot failed', err || 'Could not create dump folder.');
            return;
        }
        const path = GLib.build_filenamev([dir, 'window.png']);
        let stream = null;
        try {
            const file = Gio.File.new_for_path(path);
            stream = file.replace(null, false,
                Gio.FileCreateFlags.REPLACE_DESTINATION | Gio.FileCreateFlags.PRIVATE, null);
            const shooter = new Shell.Screenshot();
            await shooter.screenshot_window(true, false, stream);
            await stream.close_async(GLib.PRIORITY_DEFAULT, null);
            stream = null;
            notify('Window screenshot saved', path);
        } catch (e) {
            if (stream) {
                try {
                    stream.close(null);
                } catch (_e) {
                }
            }
            notify('Screenshot failed', String(e.message));
        }
    }

    _recentCores() {
        const term = findTerminal();
        if (!term) {
            this._runSimple(['recent-cores']);
            return;
        }
        try {
            const argv = term === 'ptyxis'
                ? [term, '--standalone', '--', DUMP_BIN, 'recent-cores', '--hold']
                : [term, '-e', DUMP_BIN, 'recent-cores', '--hold'];
            Gio.Subprocess.new(argv, Gio.SubprocessFlags.NONE);
        } catch (e) {
            notify('Recent core dumps', String(e.message));
        }
    }

    _clearConfirm() {
        if (this._confirmItem) {
            this._confirmItem.destroy();
            this._confirmItem = null;
        }
    }

    _confirmShellAbort() {
        if (this._confirmItem)
            return;
        const item = new PopupMenu.PopupMenuItem('Confirm: snapshot, then abort gnome-shell');
        item.label.add_style_class_name('ammonite-dumper-danger');
        item.connect('activate', () => this._runSimple(['shell-abort']));
        this._session.menu.addMenuItem(item);
        this._confirmItem = item;
        this.menu.open(true);
        this._session.setSubmenuShown(true);
    }

    destroy() {
        if (this._openId) {
            this.menu.disconnect(this._openId);
            this._openId = 0;
        }
        this._clearConfirm();
        super.destroy();
    }
});

export default class AmmoniteDumperExtension extends Extension {
    enable() {
        this._indicator = new DumperIndicator();
        Main.panel.addToStatusArea(ROLE, this._indicator, 1, 'right');
    }

    disable() {
        this._indicator?.destroy();
        this._indicator = null;
    }
}
