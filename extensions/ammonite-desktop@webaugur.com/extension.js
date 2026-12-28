/* Ammonite Desktop: pins ammonite-shell's --desktop window to the desktop layer.
 *
 * Mutter on Wayland gives GTK apps no desktop layer, so (like Ubuntu's DING)
 * this extension launches "ammonite-shell --desktop" as a trusted
 * Meta.WaylandClient and gives the window titled "@!ammonite-desktop..."
 * desktop behaviour: below everything, on every workspace, sized to the
 * primary monitor's work area, and hidden from Alt+Tab, the dock and the
 * overview. Normal Ammonite folder windows never carry that title.
 *
 * The overview hides global.window_group, so the live desktop (and its icons)
 * would vanish the moment the overview opens and pop back when it closes. To
 * keep the icons glued to the wallpaper we put a non-reactive Clutter.Clone of
 * the desktop's Meta.WindowActor into every WorkspaceBackground (the big
 * workspace view, scales with it) and every WorkspaceThumbnail (the strip) on
 * the desktop's monitor. The desktop is still not a WindowPreview, in
 * Alt+Tab or in the dock.
 *
 * Login animation: GNOME Shell enables extensions while
 * Main.layoutManager._startingUp is still true. With start-in-overview off
 * (Ubuntu's default), LayoutManager._prepareStartupAnimation() shrinks
 * uiGroup to 75% at opacity 0 and _startupAnimationSession() grows it back
 * over 500 ms. When Ammonite's desktop-skip-shell-startup-animation key is on
 * we replace that with a 550 ms fade (no zoom) of a separate cover, then the desktop icons beam
 * in from ammonite-shell itself. The start-in-overview path is left alone.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
import GLib from 'gi://GLib';
import Gio from 'gi://Gio';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import Clutter from 'gi://Clutter';
import Graphene from 'gi://Graphene';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import {StartupFade, claimInitialStartup} from './startupFade.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as Background from 'resource:///org/gnome/shell/ui/background.js';
import {HotCorner} from 'resource:///org/gnome/shell/ui/layout.js';
import {ControlsState} from 'resource:///org/gnome/shell/ui/overviewControls.js';
import {WorkspaceBackground} from 'resource:///org/gnome/shell/ui/workspace.js';
import {WorkspaceThumbnail} from 'resource:///org/gnome/shell/ui/workspaceThumbnail.js';
import {WorkspacesView} from 'resource:///org/gnome/shell/ui/workspacesView.js';

const TITLE_PREFIX = '@!ammonite-desktop';
// Prefer the packaged binary so a stale ~/.local/bin/ammonite-shell earlier in
// PATH can never shadow it; fall back to PATH lookup for source installs.
const SYSTEM_SHELL_BINARY = '/usr/bin/ammonite-shell';
const SHELL_BINARY = GLib.file_test(SYSTEM_SHELL_BINARY, GLib.FileTest.IS_EXECUTABLE)
    ? SYSTEM_SHELL_BINARY : 'ammonite-shell';
const MAX_QUICK_FAILURES = 5;
const PREFS_SCHEMA = 'com.webaugur.ammonite.preferences';
const SKIP_STARTUP_KEY = 'desktop-skip-shell-startup-animation';
const HOT_CORNERS_KEY = 'hot-corners-in-fullscreen';
const STARTUP_FADE_MS = 550;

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
        // Hide the Activities workspace-dots pill; hot corner and workspaces are unaffected.
        Main.panel.statusArea.activities?.hide();
        this._enableHotCorners();
        this._enableOverviewBackdrop();
        this._enableOverviewRow();
        this._client = null;
        this._subprocess = null;
        this._quickFailures = 0;
        this._relaunchId = 0;
        this._fitId = 0;
        this._hosts = new Map();  // WorkspaceBackground/WorkspaceThumbnail -> {kind, destroyId}
        this._clones = new Map(); // host -> {clone, ids: [[obj, id], ...]}

        // Hide the desktop from the overview (as DING does) and Alt+Tab.
        this._override(Shell.Global.prototype, 'get_window_actors',
            orig => function (...args) {
                return orig.apply(this, args).filter(a => !isManaged(a));
            });
        this._override(Meta.Display.prototype, 'get_tab_list',
            orig => function (...args) {
                return orig.apply(this, args).filter(w => !isManaged(w));
            });

        // Give every WorkspaceBackground / WorkspaceThumbnail the desktop clone,
        // including ones created after this point and ones that already exist.
        const ext = this;
        this._override(WorkspaceBackground.prototype, '_init',
            orig => function (...args) {
                orig.apply(this, args);
                ext._trackHost(this, 'background');
            });
        this._override(WorkspaceThumbnail.prototype, '_init',
            orig => function (...args) {
                orig.apply(this, args);
                ext._trackHost(this, 'thumbnail');
            });
        this._scanExistingHosts(Main.layoutManager.overviewGroup);

        this._connect(global.display, 'window-created', (_d, window) => this._watch(window));
        this._connect(global.window_manager, 'map', (_wm, actor) => {
            const window = actor.get_meta_window();
            this._watch(window);
            if (managed.has(window))
                this._syncClones();
        });
        this._connect(global.window_manager, 'switch-workspace', () => this._restack());
        this._connect(global.display, 'workareas-changed', () => this._queueFit());
        this._connect(Main.layoutManager, 'monitors-changed', () => this._queueFit());

        for (const window of global.display.list_all_windows())
            this._watch(window);

        const lm = Main.layoutManager;
        const initial = !Main.sessionMode.isGreeter && claimInitialStartup();
        if (this._skipStartupWanted() && !Main.sessionMode.isGreeter &&
            (lm._startingUp || initial)) {
            this._startupFade = new StartupFade();
            this._startupFade.start();
        }

        if (lm._startingUp) {
            this._replaceStartupAnimation();
            this._connect(lm, 'startup-complete', () => {
                this._restoreStartupAnimation();
                this._launch();
            });
            // Draw the desktop underneath the cover so it is ready when the fade starts.
            if (this._startupFade)
                this._launch();
        } else {
            this._launch();
        }
    }

    // --- Hot corners in fullscreen (webaugur/ammonite#66) -------------------

    _enableHotCorners() {
        this._hotCornerSettings = null;
        this._hotCornerBindings = [];
        try {
            const schema = Gio.SettingsSchemaSource.get_default()?.lookup(PREFS_SCHEMA, true);
            if (schema?.has_key(HOT_CORNERS_KEY))
                this._hotCornerSettings = new Gio.Settings({settings_schema: schema});
        } catch (e) {
            console.warn('Ammonite Desktop: cannot read hot corner setting: ' + e.message);
        }

        const ext = this;
        this._override(HotCorner.prototype, '_toggleOverview',
            orig => function (...args) {
                if (this._monitor.inFullscreen && !Main.overview.visible &&
                    ext._hotCornerSettings?.get_boolean(HOT_CORNERS_KEY)) {
                    if (Main.overview.shouldToggleByCornerOrButton()) {
                        Main.overview.toggle();
                        if (Main.overview.animationInProgress)
                            this._ripples.playAnimation(this._x, this._y);
                    }
                    return;
                }
                return orig.apply(this, args);
            });

        // GNOME binds _toggleOverview when constructing each HotCorner, and
        // the corners already exist when this extension starts. The first
        // trigger connection is the one made by HotCorner._init().
        for (const corner of Main.layoutManager.hotCorners) {
            const barrier = corner?._pressureBarrier;
            const id = barrier?._signalConnectionsByName?.trigger?.[0];
            const connection = id ? barrier._signalConnections[id] : null;
            if (!connection)
                continue;
            const previous = connection.callback;
            const replacement = function (...args) {
                return corner._toggleOverview(...args);
            };
            connection.callback = replacement;
            this._hotCornerBindings.push({connection, previous, replacement});
        }
    }

    _disableHotCorners() {
        for (const {connection, previous, replacement} of this._hotCornerBindings ?? []) {
            if (connection.callback === replacement)
                connection.callback = previous;
        }
        this._hotCornerBindings = [];
        this._hotCornerSettings = null;
    }

    // --- Login animation ---------------------------------------------------

    _skipStartupWanted() {
        try {
            const schema = Gio.SettingsSchemaSource.get_default()?.lookup(PREFS_SCHEMA, true);
            // An older ammonite-shell without the key: keep GNOME's animation.
            if (!schema || !schema.has_key(SKIP_STARTUP_KEY))
                return false;
            return new Gio.Settings({settings_schema: schema}).get_boolean(SKIP_STARTUP_KEY);
        } catch (e) {
            return false;
        }
    }

    _replaceStartupAnimation() {
        const lm = Main.layoutManager;
        if (lm._startInOverview || !this._skipStartupWanted())
            return;

        const fadeIn = () => {
            lm.uiGroup.remove_all_transitions();
            lm.uiGroup.set({scale_x: 1, scale_y: 1});
            // Make the desktop fully visible underneath the separate cover;
            // only the cover then fades away.
            if (this._startupFade?._cover) {
                lm.uiGroup.set({opacity: 255});
                return Promise.resolve();
            }
            return lm.uiGroup.easeAsync({
                opacity: 255,
                duration: STARTUP_FADE_MS,
                mode: Clutter.AnimationMode.EASE_OUT_QUAD,
            }).catch(() => {});
        };

        if (lm.uiGroup.get_transition('scale-x')) {
            // The zoom already started before we were enabled: cut it short.
            // Its easeAsync is cancelled, which LayoutManager ignores.
            console.log('Ammonite Desktop: GNOME Shell startup zoom already running; cut to a fade');
            fadeIn();
            return;
        }

        // Shadow the prototype method on the instance until startup-complete.
        lm._startupAnimationSession = async function () {
            console.log('Ammonite Desktop: GNOME Shell startup zoom replaced by a fade');
            await fadeIn();
        };
        this._startupOverride = true;
    }

    _restoreStartupAnimation() {
        if (!this._startupOverride)
            return;
        delete Main.layoutManager._startupAnimationSession;
        this._startupOverride = false;
    }

    // Overview backdrop: a blurred, dimmed copy of the wallpaper replaces the
    // flat grey behind the workspace view. Fades with the overview.
    _enableOverviewBackdrop() {
        this._backdropGroup = new Clutter.Actor({opacity: 0});
        Main.layoutManager.overviewGroup.insert_child_at_index(this._backdropGroup, 0);
        this._buildBackdrops();
        this._backdropSignals = [
            [Main.layoutManager, Main.layoutManager.connect('monitors-changed', () => this._buildBackdrops())],
            [Main.overview, Main.overview.connect('showing', () => this._backdropGroup.ease({
                opacity: 255, duration: 250, mode: Clutter.AnimationMode.EASE_OUT_QUAD}))],
            [Main.overview, Main.overview.connect('hiding', () => this._backdropGroup.ease({
                opacity: 0, duration: 250, mode: Clutter.AnimationMode.EASE_OUT_QUAD}))],
        ];
    }

    _buildBackdrops() {
        for (const m of this._backdropManagers ?? [])
            m.destroy();
        this._backdropManagers = [];
        this._backdropGroup.destroy_all_children();
        for (const monitor of Main.layoutManager.monitors) {
            const widget = new Clutter.Actor({
                x: monitor.x, y: monitor.y, width: monitor.width, height: monitor.height,
                clip_to_allocation: true,
            });
            widget.add_effect(new Shell.BlurEffect({radius: 60, brightness: 0.6, mode: Shell.BlurMode.ACTOR}));
            this._backdropGroup.add_child(widget);
            this._backdropManagers.push(new Background.BackgroundManager({
                container: widget, monitorIndex: monitor.index, vignette: false,
            }));
        }
    }

    // Overview top row (interim, see ammonite#18): search entry left-aligned and
    // workspace thumbnails right-aligned on the same row; the workspace view
    // takes back the row the thumbnails used to occupy.
    _enableOverviewRow() {
        const controls = Main.overview._overview?._controls;
        if (!controls)
            return;
        this._rowControls = controls;
        const proto = Object.getPrototypeOf(controls.layout_manager);
        const orig = proto._computeWorkspacesBoxForState;
        this._rowProto = proto;
        this._rowOrig = orig;
        proto._computeWorkspacesBoxForState = function (state, box, searchHeight, dashHeight, thumbnailsHeight, spacing) {
            if (state === ControlsState.WINDOW_PICKER) {
                const wb = orig.call(this, state, box, Math.max(searchHeight, thumbnailsHeight), dashHeight, 0, spacing);
                // Keep the workspace preview at the screen's aspect ratio
                // (shrink whichever side is too long, keep it centered).
                const wa = Main.layoutManager.getWorkAreaForMonitor(Main.layoutManager.primaryIndex);
                const aspect = wa.width / wa.height;
                const [x, y] = wb.get_origin();
                const [w, h] = wb.get_size();
                let nw = w, nh = h;
                if (w / h > aspect)
                    nw = Math.round(h * aspect);
                else
                    nh = Math.round(w / aspect);
                wb.set_origin(Math.round(x + (w - nw) / 2), Math.round(y + (h - nh) / 2));
                wb.set_size(nw, nh);
                return wb;
            }
            return orig.call(this, state, box, searchHeight, dashHeight, thumbnailsHeight, spacing);
        };
        // The window-picker workspace must keep the monitor work area's aspect
        // ratio or the desktop and wallpaper are drawn stretched. Size it from
        // the work area directly instead of trusting get_preferred_width().
        const fitOrig = WorkspacesView.prototype._getFirstFitSingleWorkspaceBox;
        this._fitOrig = fitOrig;
        WorkspacesView.prototype._getFirstFitSingleWorkspaceBox = function (box, spacing, vertical) {
            const wa = Main.layoutManager.getWorkAreaForMonitor(this._monitorIndex);
            if (!wa || wa.width <= 0 || wa.height <= 0 || !this._workspaces?.length)
                return fitOrig.call(this, box, spacing, vertical);
            const aspect = wa.width / wa.height;
            let [w, h] = box.get_size();
            if (w / h > aspect)
                w = Math.round(h * aspect);
            else
                h = Math.round(w / aspect);
            const [bw, bh] = box.get_size();
            const rtl = this.text_direction === Clutter.TextDirection.RTL;
            const adj = this._scrollAdjustment;
            const cur = vertical || !rtl ? adj.value : adj.upper - adj.value - 1;
            let [x1, y1] = box.get_origin();
            x1 += (bw - w) / 2;
            y1 += (bh - h) / 2;
            if (vertical)
                y1 -= cur * (h + spacing);
            else
                x1 -= cur * (w + spacing);
            const out = new Clutter.ActorBox({x1, y1});
            out.set_size(w, h);
            return out;
        };
        // One diagnostic line per overview open, so a stretched preview can be
        // measured from the journal.
        this._rowSignals = this._rowSignals ?? [];
        this._rowSignals.push([Main.overview, Main.overview.connect('shown', () => {
            try {
                const ws = controls._workspacesDisplay?._workspacesViews?.[0]?._workspaces?.[0];
                const bg = ws?._background;
                const kids = bg?._bin?.get_children().map(k => `${k.name}:${k.width}x${k.height}@${k.scale_x.toFixed(3)},${k.scale_y.toFixed(3)}`);
                console.log(`ammonite-desktop overview: ws=${ws?.width}x${ws?.height}@${ws?.scale_x},${ws?.scale_y} bin=${bg?._bin?.width}x${bg?._bin?.height}@${bg?._bin?.scale_x},${bg?._bin?.scale_y} kids=${kids}`);
            } catch (e) {
                console.log(`ammonite-desktop overview diag: ${e}`);
            }
        })]);
        const entry = controls._searchEntry;
        this._rowEntryAlign = entry.x_align;
        entry.x_align = Clutter.ActorAlign.START;
        this._rowEntryStyle = entry.get_style();
        entry.set_style(`${this._rowEntryStyle ?? ''} margin-left: 24px;`);
        const thumbs = controls._thumbnailsBox;
        const bin = controls._searchEntryBin;
        const place = () => {
            if (!thumbs.has_allocation() || !bin.has_allocation())
                return;
            // Work area, so the left dock is not covered.
            const mon = Main.layoutManager.getWorkAreaForMonitor(Main.layoutManager.primaryIndex);
            // Search entry: pin its left edge 24px from the monitor's left edge.
            const [ex] = entry.get_transformed_position();
            entry.translation_x += Math.round(mon.x + 24 - ex);
            // Thumbnails: vertically centered on the search row...
            const tb = thumbs.get_allocation_box();
            thumbs.translation_y = Math.round(bin.get_allocation_box().y1 +
                (bin.get_allocation_box().get_height() - tb.get_height()) / 2 - tb.y1);
            // ...and their visible strip's right edge 24px from the monitor's right edge.
            const items = thumbs._thumbnails ?? [];
            const last = items[items.length - 1];
            if (last) {
                const [lx] = last.get_transformed_position();
                const [lw] = last.get_transformed_size();
                thumbs.translation_x += Math.round(mon.x + mon.width - 24 - (lx + lw));
            }
        };
        this._rowSignals.push(
            [thumbs, thumbs.connect('notify::allocation', place)],
            [bin, bin.connect('notify::allocation', place)],
            [entry, entry.connect('notify::allocation', place)],
        );
        controls.queue_relayout();
    }

    _disableOverviewRow() {
        if (this._fitOrig)
            WorkspacesView.prototype._getFirstFitSingleWorkspaceBox = this._fitOrig;
        this._fitOrig = null;
        if (this._rowProto && this._rowOrig)
            this._rowProto._computeWorkspacesBoxForState = this._rowOrig;
        this._rowProto = this._rowOrig = null;
        for (const [obj, id] of this._rowSignals ?? [])
            obj.disconnect(id);
        this._rowSignals = null;
        const c = this._rowControls;
        if (c) {
            c._searchEntry.x_align = this._rowEntryAlign ?? Clutter.ActorAlign.CENTER;
            c._searchEntry.set_style(this._rowEntryStyle ?? null);
            c._thumbnailsBox.translation_x = 0;
            c._searchEntry.translation_x = 0;
            c._thumbnailsBox.translation_y = 0;
            c.queue_relayout();
        }
        this._rowControls = null;
    }

    _disableOverviewBackdrop() {
        for (const [obj, id] of this._backdropSignals ?? [])
            obj.disconnect(id);
        this._backdropSignals = null;
        for (const m of this._backdropManagers ?? [])
            m.destroy();
        this._backdropManagers = null;
        this._backdropGroup?.destroy();
        this._backdropGroup = null;
    }

    disable() {
        this._enabled = false;
        this._disableHotCorners();
        this._startupFade?.destroy();
        this._startupFade = null;
        Main.panel.statusArea.activities?.show();
        this._disableOverviewBackdrop();
        this._disableOverviewRow();
        this._restoreStartupAnimation();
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
        for (const host of [...this._hosts.keys()])
            this._untrackHost(host);
        this._hosts = null;
        this._clones = null;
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
        this._syncClones();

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
        this._startupFade?.desktopReady();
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
        this._syncClones();
    }

    // --- Desktop clones in the overview ---------------------------------

    // The desktop window and its compositor actor, once it is mapped.
    _desktop() {
        for (const window of managed) {
            const actor = window.get_compositor_private();
            if (actor && window.get_monitor() >= 0)
                return {window, actor};
        }
        return null;
    }

    _scanExistingHosts(actor) {
        if (actor instanceof WorkspaceBackground)
            this._trackHost(actor, 'background');
        else if (actor instanceof WorkspaceThumbnail)
            this._trackHost(actor, 'thumbnail');
        for (const child of actor.get_children())
            this._scanExistingHosts(child);
    }

    _trackHost(host, kind) {
        if (!this._hosts || this._hosts.has(host))
            return;
        const destroyId = host.connect('destroy', () => {
            // The host takes its children (our clone) down with it.
            this._hosts?.delete(host);
            this._removeClone(host);
        });
        this._hosts.set(host, {kind, destroyId});
        this._addClone(host);
    }

    _untrackHost(host) {
        const info = this._hosts?.get(host);
        this._removeClone(host);
        if (info) {
            try {
                host.disconnect(info.destroyId);
            } catch (e) {}
            this._hosts.delete(host);
        }
    }

    // (Re)build every clone: the desktop window may have appeared, gone, or
    // moved to another monitor.
    _syncClones() {
        if (!this._hosts)
            return;
        const desktop = this._desktop();
        for (const [host, info] of this._hosts) {
            const entry = this._clones.get(host);
            const wanted = desktop && desktop.window.get_monitor() === this._hostMonitor(host, info)
                ? desktop.actor : null;
            if ((entry?.actor ?? null) === wanted)
                continue;
            this._removeClone(host);
            this._addClone(host);
        }
    }

    _hostMonitor(host, info) {
        return info.kind === 'background' ? host._monitorIndex : host.monitorIndex;
    }

    _addClone(host) {
        const info = this._hosts?.get(host);
        const desktop = this._desktop();
        if (!info || !desktop || this._clones.has(host))
            return;
        const {window, actor} = desktop;
        if (window.get_monitor() !== this._hostMonitor(host, info))
            return;

        const clone = new Clutter.Clone({
            name: 'ammonite-desktop-clone',
            source: actor,
            reactive: false, // clicks fall through to the workspace: exit overview as usual
        });
        const ids = [];
        if (info.kind === 'background') {
            // Shell.WorkspaceBackground allocates _bin as the work area scaled
            // by the overview state, so _bin always has the work area's aspect
            // ratio (WorkspaceLayout's preferred size enforces it) but not its
            // size. Filling _bin with an expanded Clutter.Clone would stretch
            // the desktop window actor to whatever box it gets, X and Y
            // independently, and misplace it whenever the actor is not
            // exactly the work area (client-side shadow or invisible borders).
            // Keep the clone at the actor's own size and scale it uniformly
            // (scale_x === scale_y) about the work area origin instead, so
            // progress 0 (_bin == work area) is pixel identical to the live
            // desktop and the zoom never changes the icons' proportions.
            clone.set({
                x_align: Clutter.ActorAlign.START,
                y_align: Clutter.ActorAlign.START,
                x_expand: false,
                y_expand: false,
                pivot_point: new Graphene.Point({x: 0, y: 0}),
            });
            const fit = () => this._fitBackgroundClone(host, clone, actor);
            ids.push([host._bin, host._bin.connect('notify::allocation', fit)]);
            ids.push([actor, actor.connect('notify::position', fit)]);
            ids.push([actor, actor.connect('notify::width', fit)]);
            ids.push([actor, actor.connect('notify::height', fit)]);
            ids.push([global.display, global.display.connect('workareas-changed', fit)]);
            // _bin's Clutter.BinLayout still allocates the clone the whole
            // _bin, and Clutter.Clone paints its source scaled to its
            // allocation, so the clone is already scaled by _bin / work area.
            // Scaling the clone again by that same factor (#58) shrank the
            // icons by the overview ratio squared. Keep the clone at the
            // actor's own size inside a FixedLayout holder (which never
            // stretches its children) that fills _bin, so only the uniform
            // scale below applies.
            const holder = new Clutter.Actor({
                name: 'ammonite-desktop-clone-holder',
                layout_manager: new Clutter.FixedLayout(),
                x_expand: true,
                y_expand: true,
            });
            clone.set_position(0, 0);
            holder.add_child(clone);
            clone._ammoniteHolder = holder;
            host._bin.add_child(holder);
            fit();
        } else {
            // _contents is in stage coordinates under the work area porthole, like
            // the WindowClones: same position as the real actor, below the windows.
            clone.set_position(actor.x, actor.y);
            ids.push([actor, actor.connect('notify::position',
                () => clone.set_position(actor.x, actor.y))]);
            host._contents.add_child(clone);
            host._contents.set_child_below_sibling(clone, null);
        }
        ids.push([actor, actor.connect('destroy', () => this._removeClone(host))]);
        clone.connect('destroy', () => {
            for (const [obj, id] of ids) {
                try {
                    obj.disconnect(id);
                } catch (e) {}
            }
            if (this._clones?.get(host)?.clone === clone)
                this._clones.delete(host);
        });
        this._clones.set(host, {clone, actor});
    }

    // Lay the desktop clone out inside a WorkspaceBackground's _bin: actor size,
    // one uniform scale for both axes, anchored at the work area's origin.
    _fitBackgroundClone(host, clone, actor) {
        const bin = host._bin;
        const area = Main.layoutManager.getWorkAreaForMonitor(host._monitorIndex);
        const [binW, binH] = bin.get_size();
        if (!area || area.width <= 0 || area.height <= 0 || binW <= 0 || binH <= 0 ||
            actor.width <= 0 || actor.height <= 0)
            return;
        if (clone.width !== actor.width || clone.height !== actor.height)
            clone.set_size(actor.width, actor.height);
        // _bin has the work area's aspect ratio, so these are equal up to
        // rounding; min() guarantees scale_x === scale_y and never overflows.
        const scale = Math.min(binW / area.width, binH / area.height);
        // Centre in the unlikely case the ratios differ (letterbox, no stretch).
        const offX = (binW - area.width * scale) / 2;
        const offY = (binH - area.height * scale) / 2;
        clone.set({
            scale_x: scale,
            scale_y: scale,
            translation_x: offX + (actor.x - area.x) * scale,
            translation_y: offY + (actor.y - area.y) * scale,
        });
    }

    _removeClone(host) {
        const entry = this._clones?.get(host);
        if (!entry)
            return;
        this._clones.delete(host);
        const holder = entry.clone._ammoniteHolder;
        entry.clone.destroy(); // its destroy handler drops the actor signals
        holder?.destroy();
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
            this._syncClones(); // the desktop may have moved to another monitor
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
        // A hung xdg-desktop-portal must never leave the desktop undrawn: GTK 4 and
        // libadwaita make blocking portal calls at startup (Settings and Registry
        // versions, 25 s D-Bus timeout each). The desktop window needs neither.
        const gdkDebug = GLib.getenv('GDK_DEBUG');
        launcher.setenv('GDK_DEBUG', gdkDebug ? gdkDebug + ',no-portals' : 'no-portals', true);
        launcher.setenv('ADW_DISABLE_PORTAL', '1', true);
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
