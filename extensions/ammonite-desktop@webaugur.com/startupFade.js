// Temporary login cover. Only this separate actor changes opacity; the desktop
// underneath always remains visible. A hard timer removes the cover even if a
// startup or window signal never arrives.
import GLib from 'gi://GLib';
import Gio from 'gi://Gio';
import Clutter from 'gi://Clutter';
import St from 'gi://St';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const HANDOFF_FRAME = '/run/ammonite-splash-handoff.png';
const FADE_MS = 550;
const HARD_LIMIT_MS = 4000;
const DESKTOP_WAIT_MS = 2500;

export class StartupFade {
    constructor() {
        this._cover = null;
        this._hardId = 0;
        this._waitId = 0;
        this._readyId = 0;
        this._signals = [];
        this._fading = false;
        this._startupDone = false;
        this._desktopReady = false;
    }

    start() {
        const lm = Main.layoutManager;
        try {
            const cover = new St.Widget({
                name: 'ammonite-startup-fade',
                reactive: false,
                can_focus: false,
                x: 0, y: 0,
                width: global.stage.width,
                height: global.stage.height,
                style: 'background-color: #000000;',
                opacity: 255,
            });
            this._cover = cover;
            cover.add_constraint(new Clutter.BindConstraint({
                source: global.stage,
                coordinate: Clutter.BindCoordinate.ALL,
            }));

            // Arm the failsafe before putting anything on screen.
            this._hardId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, HARD_LIMIT_MS, () => {
                this._hardId = 0;
                this.destroy();
                return GLib.SOURCE_REMOVE;
            });

            const primary = lm.primaryMonitor;
            const file = Gio.File.new_for_path(HANDOFF_FRAME);
            const haveFrame = file.query_exists(null);
            if (primary && haveFrame) {
                const image = new St.Widget({
                    reactive: false,
                    x: primary.x, y: primary.y,
                    width: primary.width, height: primary.height,
                    style: 'background-image: url("' + file.get_uri() + '"); ' +
                        'background-size: cover; background-repeat: no-repeat; background-position: center;',
                });
                cover.add_child(image);
            }

            global.stage.add_child(cover);
            cover.connect('destroy', () => {
                if (this._cover === cover) {
                    this._cover = null;
                    this._clear();
                }
            });

            this._connect(lm, 'startup-prepared', () => this._raise());
            this._connect(lm, 'startup-complete', () => this._onStartupComplete());
            this._connect(global.window_manager, 'map', (_wm, actor) => {
                const title = actor.get_meta_window()?.get_title();
                if (typeof title === 'string' && title.startsWith('@!ammonite-desktop'))
                    this.desktopReady();
            });
            console.log('Ammonite Desktop: startup cover added (' + (haveFrame ? 'splash frame' : 'black') + ')');
            if (!lm._startingUp)
                this._onStartupComplete();
        } catch (e) {
            console.warn('Ammonite Desktop: startup cover failed: ' + e.message);
            this.destroy();
        }
    }

    _connect(obj, signal, cb) {
        this._signals.push([obj, obj.connect(signal, cb)]);
    }

    _raise() {
        if (this._cover?.get_parent())
            global.stage.set_child_above_sibling(this._cover, null);
    }

    _onStartupComplete() {
        if (!this._cover || this._startupDone)
            return;
        this._startupDone = true;
        this._raise();
        if (this._desktopReady) {
            this._scheduleFade();
            return;
        }
        this._waitId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, DESKTOP_WAIT_MS, () => {
            this._waitId = 0;
            this._fade();
            return GLib.SOURCE_REMOVE;
        });
    }

    desktopReady() {
        if (!this._cover)
            return;
        this._desktopReady = true;
        if (this._startupDone)
            this._scheduleFade();
    }

    _scheduleFade() {
        if (this._readyId || this._fading || !this._cover)
            return;
        // Let the desktop window paint its first frame underneath the cover.
        this._readyId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 120, () => {
            this._readyId = 0;
            this._fade();
            return GLib.SOURCE_REMOVE;
        });
    }

    _fade() {
        if (!this._cover || this._fading)
            return;
        this._fading = true;
        try {
            this._raise();
            console.log('Ammonite Desktop: fading startup cover to the desktop');
            this._cover.ease({
                opacity: 0,
                duration: FADE_MS,
                mode: Clutter.AnimationMode.EASE_IN_OUT_QUAD,
                onStopped: () => this.destroy(),
            });
        } catch (e) {
            console.warn('Ammonite Desktop: startup fade failed: ' + e.message);
            this.destroy();
        }
    }

    _clear() {
        for (const id of [this._hardId, this._waitId, this._readyId]) {
            if (id)
                GLib.source_remove(id);
        }
        this._hardId = this._waitId = this._readyId = 0;
        for (const [obj, id] of this._signals)
            obj.disconnect(id);
        this._signals = [];
    }

    destroy() {
        this._clear();
        const cover = this._cover;
        this._cover = null;
        if (cover) {
            cover.remove_all_transitions();
            cover.destroy();
            console.log('Ammonite Desktop: startup cover removed');
        }
    }
}

// Extensions load asynchronously, so this one may be enabled after GNOME's
// startup animation. Return true only once per GNOME Shell process.
export function claimInitialStartup() {
    try {
        const info = Gio.File.new_for_path('/proc/self').query_info(
            'standard::symlink-target', Gio.FileQueryInfoFlags.NOFOLLOW_SYMLINKS, null);
        const pid = info.get_symlink_target();
        const marker = Gio.File.new_for_path(
            GLib.build_filenamev([GLib.get_user_runtime_dir(), 'ammonite-desktop-fade-' + pid]));
        if (marker.query_exists(null))
            return false;
        marker.replace_contents(new Uint8Array([49]), null, false, Gio.FileCreateFlags.NONE, null);
        return true;
    } catch (e) {
        return false;
    }
}
