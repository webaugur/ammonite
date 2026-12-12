/* Ammonite Desktop: pins ammonite-shell's --desktop window to the desktop layer.
 *
 * Mutter on Wayland gives GTK apps no desktop layer, so (like Ubuntu's DING)
 * this extension launches "ammonite-shell --desktop" as a trusted
 * Meta.WaylandClient and gives the window titled "@!ammonite-desktop..."
 * desktop behaviour: below everything, on every workspace, sized to the
 * primary monitor's work area, and hidden from Alt+Tab, the dock and the
 * overview. Normal Ammonite folder windows never carry that title.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
import GLib from 'gi://GLib';
import Gio from 'gi://Gio';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const TITLE_PREFIX = '@!ammonite-desktop';
// Prefer the packaged binary so a stale ~/.local/bin/ammonite-shell earlier in
// PATH can never shadow it; fall back to PATH lookup for source installs.
const SYSTEM_SHELL_BINARY = '/usr/bin/ammonite-shell';
const SHELL_BINARY = GLib.file_test(SYSTEM_SHELL_BINARY, GLib.FileTest.IS_EXECUTABLE)
    ? SYSTEM_SHELL_BINARY : 'ammonite-shell';
const MAX_QUICK_FAILURES = 5;

let managed = new Set();

function isDesktopTitle(window) {
    const title = window?.get_title?.();
    return typeof title === 'string' && title.startsWith(TITLE_PREFIX);
}

function isManaged(item) {
    const window = item?.get_meta_window ? item.get_meta_window() : item;
    return managed.has(window);
}

export default class AmmoniteDesktopExtension extends Extension {
    enable() {
        managed = new Set();
        this._enabled = true;
        this._signals = [];
        this._windowSignals = new Map();
        this._titleWatches = new Map();
        this._overrides = [];
        this._client = null;
        this._subprocess = null;
        this._quickFailures = 0;
        this._relaunchId = 0;
        this._fitId = 0;

        // Hide the desktop from the overview (as DING does) and Alt+Tab.
        this._override(Shell.Global.prototype, 'get_window_actors',
            orig => function (...args) {
                return orig.apply(this, args).filter(a => !isManaged(a));
            });
        this._override(Meta.Display.prototype, 'get_tab_list',
            orig => function (...args) {
                return orig.apply(this, args).filter(w => !isManaged(w));
            });

        this._connect(global.display, 'window-created', (_d, window) => this._watch(window));
        this._connect(global.window_manager, 'map', (_wm, actor) => this._watch(actor.get_meta_window()));
        this._connect(global.window_manager, 'switch-workspace', () => this._restack());
        this._connect(global.display, 'workareas-changed', () => this._queueFit());
        this._connect(Main.layoutManager, 'monitors-changed', () => this._queueFit());

        for (const window of global.display.list_all_windows())
            this._watch(window);

        if (Main.layoutManager._startingUp)
            this._connect(Main.layoutManager, 'startup-complete', () => this._launch());
        else
            this._launch();
    }

    disable() {
        this._enabled = false;
        for (const id of [this._relaunchId, this._fitId]) {
            if (id)
                GLib.source_remove(id);
        }
        this._relaunchId = this._fitId = 0;
        for (const [obj, id] of this._signals)
            obj.disconnect(id);
        this._signals = [];
        for (const [window, id] of this._titleWatches)
            window.disconnect(id);
        this._titleWatches.clear();
        for (const window of [...managed])
            this._release(window);
        for (const [proto, name, orig] of this._overrides.reverse())
            proto[name] = orig;
        this._overrides = [];
        managed = new Set();

        // Close the desktop window cleanly; the desktop instance then exits.
        try {
            Gio.Subprocess.new([SHELL_BINARY, '--close-desktop'], Gio.SubprocessFlags.NONE);
        } catch (e) {
            console.warn(`Ammonite Desktop: ${SHELL_BINARY} --close-desktop failed: ${e.message}`);
        }
        this._client = null;
        this._subprocess = null;
    }

    _connect(obj, signal, callback) {
        this._signals.push([obj, obj.connect(signal, callback)]);
    }

    _override(proto, name, makeReplacement) {
        const orig = proto[name];
        this._overrides.push([proto, name, orig]);
        proto[name] = makeReplacement(orig);
    }

    // Windows may get their title after window-created, so watch each one
    // until it is mapped with (or changes to) the marker title.
    _watch(window) {
        if (!window || managed.has(window))
            return;
        if (isDesktopTitle(window)) {
            this._unwatchTitle(window);
            this._manage(window);
            return;
        }
        if (this._titleWatches.has(window))
            return;
        this._titleWatches.set(window, window.connect('notify::title', () => this._watch(window)));
        window.connect('unmanaged', () => this._unwatchTitle(window));
    }

    _unwatchTitle(window) {
        const id = this._titleWatches.get(window);
        if (id) {
            window.disconnect(id);
            this._titleWatches.delete(window);
        }
    }

    _manage(window) {
        managed.add(window);
        const ids = [
            window.connect_after('raised', () => window.lower()),
            window.connect('notify::minimized', () => {
                if (window.minimized)
                    window.unminimize();
            }),
            window.connect('notify::above', () => {
                if (window.above)
                    window.unmake_above();
            }),
            window.connect('position-changed', () => this._queueFit()),
            window.connect('size-changed', () => this._queueFit()),
            window.connect('unmanaged', () => {
                this._release(window);
                if (this._enabled && !this._subprocess)
                    this._scheduleLaunch(1000);
            }),
        ];
        this._windowSignals.set(window, ids);

        // Trusted client (we launched it): Mutter's own skip-taskbar flag
        // also keeps it out of the dock and workspace thumbnails.
        const trusted = this._isTrusted(window);
        if (trusted) {
            if (window.hide_from_window_list)
                window.hide_from_window_list(); // Mutter 18 (GNOME 50)
            else
                this._client.hide_from_window_list(window);
        }
        window.set_type?.(Meta.WindowType.DESKTOP);
        window.stick();
        window.lower();
        this._fit(window);
        console.log('Ammonite Desktop: pinned desktop window ' +
            `"${window.get_title()}" (trusted: ${trusted})`);
    }

    _isTrusted(window) {
        if (!this._client)
            return false;
        try {
            if (this._client.owns_window) // Mutter 18 (GNOME 50)
                return this._client.owns_window(window);
            return this._client.query_window_belongs_to(window);
        } catch (e) {
            return false;
        }
    }

    _release(window) {
        const ids = this._windowSignals.get(window) ?? [];
        for (const id of ids) {
            try {
                window.disconnect(id);
            } catch (e) {}
        }
        this._windowSignals.delete(window);
        managed.delete(window);
    }

    _fit(window) {
        const monitor = Main.layoutManager.primaryIndex;
        if (monitor < 0)
            return;
        const area = Main.layoutManager.getWorkAreaForMonitor(monitor);
        const rect = window.get_frame_rect();
        if (rect.x === area.x && rect.y === area.y &&
            rect.width === area.width && rect.height === area.height)
            return;
        if (window.is_maximized?.())
            window.unmaximize();
        window.move_resize_frame(false, area.x, area.y, area.width, area.height);
    }

    _queueFit() {
        if (this._fitId)
            return;
        this._fitId = GLib.timeout_add(GLib.PRIORITY_LOW, 250, () => {
            this._fitId = 0;
            for (const window of managed)
                this._fit(window);
            return GLib.SOURCE_REMOVE;
        });
    }

    _restack() {
        const workspace = global.workspace_manager.get_active_workspace();
        for (const window of managed) {
            if (!window.located_on_workspace(workspace))
                window.stick();
            window.lower();
        }
    }

    _scheduleLaunch(delay) {
        if (this._relaunchId || !this._enabled)
            return;
        this._relaunchId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, delay, () => {
            this._relaunchId = 0;
            this._launch();
            return GLib.SOURCE_REMOVE;
        });
    }

    // Same launch path as DING: Meta.WaylandClient.new_subprocess (Mutter 49+).
    _launch() {
        if (!this._enabled || this._subprocess || managed.size > 0)
            return;
        const argv = [SHELL_BINARY, '--desktop'];
        const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
        launcher.set_cwd(GLib.get_home_dir());
        try {
            if ((Meta.is_wayland_compositor === undefined || Meta.is_wayland_compositor()) && Meta.WaylandClient.new_subprocess) {
                this._client = Meta.WaylandClient.new_subprocess(global.context, launcher, argv);
                this._subprocess = this._client.get_subprocess();
            } else {
                this._client = null;
                this._subprocess = launcher.spawnv(argv);
            }
        } catch (e) {
            console.warn(`Ammonite Desktop: could not launch ${argv.join(' ')}: ${e.message}`);
            this._client = null;
            this._subprocess = null;
            this._scheduleLaunch(5000);
            return;
        } finally {
            launcher.close?.();
        }

        const proc = this._subprocess;
        const started = GLib.get_monotonic_time();
        proc.wait_async(null, (p, res) => {
            try {
                p.wait_finish(res);
            } catch (e) {}
            if (proc !== this._subprocess)
                return;
            this._subprocess = null;
            this._client = null;
            // Exited because another desktop instance already shows it: fine.
            if (!this._enabled || managed.size > 0)
                return;
            const quick = GLib.get_monotonic_time() - started < 2000000;
            this._quickFailures = quick ? this._quickFailures + 1 : 0;
            if (this._quickFailures > MAX_QUICK_FAILURES) {
                console.warn('Ammonite Desktop: ammonite-shell --desktop keeps exiting; giving up');
                return;
            }
            this._scheduleLaunch(quick ? 1000 : 100);
        });
    }
}
