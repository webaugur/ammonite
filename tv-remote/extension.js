// Ammonite TV Remote: GNOME Shell top-panel remote for a Samsung Tizen TV over IP.
// SPDX-License-Identifier: GPL-3.0-or-later

import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import St from 'gi://St';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import * as Slider from 'resource:///org/gnome/shell/ui/slider.js';

import {TvClient} from './tvClient.js';

const VOLUME_DEBOUNCE_MS = 120;
const STARTUP_REFRESH_MS = 3000;
const SCROLL_STEP = 2;
const PANEL_SLIDER_WIDTH = 90;

const APPS = [
    ['YouTube', '111299001912'],
    ['Prime Video', '3201512006785'],
    ['Disney+', '3201901017640'],
    ['Clocky', 'ClockyFace.Clocky'],
];

function scrollDirection(event) {
    const dir = event.get_scroll_direction();
    if (dir === Clutter.ScrollDirection.UP)
        return 1;
    if (dir === Clutter.ScrollDirection.DOWN)
        return -1;
    if (dir === Clutter.ScrollDirection.SMOOTH) {
        const [, dy] = event.get_scroll_delta();
        if (dy < 0)
            return 1;
        if (dy > 0)
            return -1;
    }
    return 0;
}

const TvIndicator = GObject.registerClass(
class TvIndicator extends PanelMenu.Button {
    // One status-area widget holding the TV icon and the compact TV volume
    // slider side by side (ammonite#55). Two separate status-area widgets let
    // ubuntu-appindicators insert icons (Grok Bot) between them.
    _init(owner) {
        super._init(0.5, 'TV Remote');
        this._owner = owner;
        this.add_style_class_name('ammonite-tv-button');
        const box = new St.BoxLayout({
            style_class: 'ammonite-tv-panel-box',
            y_align: Clutter.ActorAlign.CENTER,
        });
        this._icon = new St.Icon({
            icon_name: 'video-display-symbolic',
            style_class: 'system-status-icon',
        });
        box.add_child(this._icon);

        this._slider = new Slider.Slider(0);
        this._slider.add_style_class_name('ammonite-tv-panel-slider');
        this._slider.width = PANEL_SLIDER_WIDTH;
        this._slider.y_align = Clutter.ActorAlign.CENTER;
        this._slider.accessible_name = 'TV Volume';
        box.add_child(this._slider);
        this.add_child(box);

        // The button's click gesture toggles the menu on any press inside it.
        // Presses that land on the slider must only drag the slider, so gate
        // the gesture in the capture phase before it sees the press.
        this.connect('captured-event', (_a, event) => {
            const type = event.type();
            if (type === Clutter.EventType.BUTTON_PRESS ||
                type === Clutter.EventType.TOUCH_BEGIN ||
                type === Clutter.EventType.BUTTON_RELEASE ||
                type === Clutter.EventType.TOUCH_END) {
                const src = event.get_source();
                const onSlider = Boolean(this._slider.visible && src &&
                    (src === this._slider || this._slider.contains(src)));
                if (this.menu)
                    this._clickGesture.set_enabled(!onSlider);
            }
            return Clutter.EVENT_PROPAGATE;
        });

        this.connect('scroll-event', (_a, event) => owner.onScroll(event));
        box.connect('scroll-event', (_a, event) => owner.onScroll(event));
    }

    setSliderVisible(visible) {
        this._slider.visible = visible;
    }
});

export default class SamsungTvRemoteExtension extends Extension {
    enable() {
        this._settings = this.getSettings();
        this._client = new TvClient(this._clientOptions());
        this._client.onTokenSaved = () => this._updatePairStatus();
        this._client.onPairingNeeded = () => this._setStatus('Pairing needed');

        this._volume = null;      // last known TV volume 0..100
        this._muted = false;
        this._syncing = false;    // true while updating sliders programmatically
        this._pendingVolume = null;
        this._playing = false;
        this._timers = new Set();
        this._volumeDebounceId = 0;
        this._settingsIds = [];
        this._menuOpenId = 0;

        this._indicator = new TvIndicator(this);
        Main.panel.addToStatusArea(this.uuid, this._indicator, 1, 'right');
        this._buildMenu();

        this._indicator._slider.connect('notify::value', () => {
            if (this._syncing)
                return;
            this._onSliderMoved(Math.round(this._indicator._slider.value * 100));
        });
        this._applyPanelSliderVisibility();

        this._menuOpenId = this._indicator.menu.connect('open-state-changed', (_m, open) => {
            if (open)
                this.refresh();
        });

        for (const key of ['tv-host', 'tv-mac', 'ws-port', 'rest-port', 'upnp-port', 'token-file', 'client-name']) {
            this._settingsIds.push(this._settings.connect(`changed::${key}`, () => {
                this._client.updateOptions(this._clientOptions());
                this.refresh();
            }));
        }
        this._settingsIds.push(this._settings.connect('changed::show-panel-slider',
            () => this._applyPanelSliderVisibility()));

        this._updatePairStatus();
        this._later(STARTUP_REFRESH_MS, () => this.refresh());
    }

    disable() {
        for (const id of this._timers)
            GLib.source_remove(id);
        this._timers.clear();
        if (this._volumeDebounceId) {
            GLib.source_remove(this._volumeDebounceId);
            this._volumeDebounceId = 0;
        }
        for (const id of this._settingsIds)
            this._settings.disconnect(id);
        this._settingsIds = [];
        if (this._menuOpenId) {
            this._indicator.menu.disconnect(this._menuOpenId);
            this._menuOpenId = 0;
        }
        this._client?.destroy();
        this._client = null;
        this._indicator?.destroy();
        this._indicator = null;
        this._settings = null;
    }

    _later(ms, fn) {
        const id = GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
            this._timers.delete(id);
            fn();
            return GLib.SOURCE_REMOVE;
        });
        this._timers.add(id);
        return id;
    }

    _clientOptions() {
        const s = this._settings;
        return {
            host: s.get_string('tv-host'),
            mac: s.get_string('tv-mac'),
            wsPort: s.get_int('ws-port'),
            restPort: s.get_int('rest-port'),
            upnpPort: s.get_int('upnp-port'),
            tokenFile: s.get_string('token-file'),
            clientName: s.get_string('client-name'),
        };
    }

    _applyPanelSliderVisibility() {
        if (this._indicator)
            this._indicator.setSliderVisible(this._settings.get_boolean('show-panel-slider'));
    }

    // ---------- menu construction ----------

    _row(children, styleClass = 'ammonite-tv-row') {
        const item = new PopupMenu.PopupBaseMenuItem({reactive: false, can_focus: false});
        const box = new St.BoxLayout({style_class: styleClass, x_expand: true});
        for (const c of children)
            box.add_child(c);
        item.add_child(box);
        this._indicator.menu.addMenuItem(item);
        return {item, box};
    }

    _button(label, onClick, {icon = null, style = ''} = {}) {
        const btn = new St.Button({
            style_class: `button ammonite-tv-btn ${style}`.trim(),
            can_focus: true,
            x_expand: true,
            accessible_name: label,
        });
        if (icon) {
            btn.set_child(new St.Icon({icon_name: icon, icon_size: 16}));
            btn.accessible_name = label;
        } else {
            btn.set_label(label);
        }
        btn.connect('clicked', () => onClick());
        return btn;
    }

    _keyButton(label, key, opts = {}) {
        return this._button(label, () => this._sendKey(key), opts);
    }

    _buildMenu() {
        const menu = this._indicator.menu;

        // Header: name + status dot + refresh
        this._nameLabel = new St.Label({
            text: 'Samsung TV',
            style_class: 'ammonite-tv-name',
            y_align: Clutter.ActorAlign.CENTER,
            x_expand: true,
        });
        this._dot = new St.Widget({
            style_class: 'ammonite-tv-dot ammonite-tv-dot-unknown',
            y_align: Clutter.ActorAlign.CENTER,
        });
        this._statusLabel = new St.Label({
            text: 'Checking…',
            style_class: 'ammonite-tv-status',
            y_align: Clutter.ActorAlign.CENTER,
        });
        const refresh = this._button('Refresh', () => this.refresh(),
            {icon: 'view-refresh-symbolic', style: 'ammonite-tv-icon-btn'});
        refresh.x_expand = false;
        this._row([this._dot, this._nameLabel, this._statusLabel, refresh], 'ammonite-tv-header');

        // Volume: mute + slider + readout
        this._muteBtn = this._button('Mute', () => this._toggleMute(),
            {icon: 'audio-volume-high-symbolic', style: 'ammonite-tv-icon-btn'});
        this._muteBtn.x_expand = false;
        this._muteIcon = this._muteBtn.get_child();
        this._menuSlider = new Slider.Slider(0);
        this._menuSlider.add_style_class_name('ammonite-tv-menu-slider');
        this._menuSlider.x_expand = true;
        this._menuSlider.y_align = Clutter.ActorAlign.CENTER;
        this._menuSlider.accessible_name = 'TV Volume';
        this._menuSlider.connect('notify::value', () => {
            if (this._syncing)
                return;
            this._onSliderMoved(Math.round(this._menuSlider.value * 100));
        });
        this._menuSlider.connect('scroll-event', (_a, event) => this.onScroll(event));
        this._volLabel = new St.Label({
            text: '--',
            style_class: 'ammonite-tv-vol-label',
            y_align: Clutter.ActorAlign.CENTER,
        });
        this._row([this._muteBtn, this._menuSlider, this._volLabel], 'ammonite-tv-volume-row');

        menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        // Quick controls
        this._row([
            this._keyButton('Power', 'KEY_POWER', {icon: 'system-shutdown-symbolic'}),
            this._button('Wake', () => this._wake(), {icon: 'system-reboot-symbolic'}),
            this._keyButton('Source', 'KEY_SOURCE'),
            this._keyButton('Home', 'KEY_HOME', {icon: 'go-home-symbolic'}),
        ]);
        this._row([
            this._keyButton('HDMI 1', 'KEY_HDMI1'),
            this._keyButton('HDMI 2', 'KEY_HDMI2'),
            this._keyButton('TV', 'KEY_TV'),
        ]);

        // D-pad
        const up = this._keyButton('Up', 'KEY_UP', {icon: 'pan-up-symbolic'});
        const down = this._keyButton('Down', 'KEY_DOWN', {icon: 'pan-down-symbolic'});
        const left = this._keyButton('Left', 'KEY_LEFT', {icon: 'pan-start-symbolic'});
        const right = this._keyButton('Right', 'KEY_RIGHT', {icon: 'pan-end-symbolic'});
        const ok = this._button('OK', () => this._sendKey('KEY_ENTER'), {style: 'ammonite-tv-ok'});
        const spacer = () => new St.Widget({x_expand: true});
        this._row([spacer(), up, spacer()], 'ammonite-tv-dpad-row');
        this._row([left, ok, right], 'ammonite-tv-dpad-row');
        this._row([spacer(), down, spacer()], 'ammonite-tv-dpad-row');
        this._row([
            this._keyButton('Back', 'KEY_RETURN'),
            this._keyButton('Menu', 'KEY_MENU'),
            this._keyButton('Info', 'KEY_INFO'),
        ]);

        // Channel & media
        this._row([
            this._keyButton('Ch −', 'KEY_CHDOWN'),
            this._keyButton('Ch +', 'KEY_CHUP'),
            this._button('Play/Pause', () => {
                this._playing = !this._playing;
                this._sendKey(this._playing ? 'KEY_PLAY' : 'KEY_PAUSE');
            }, {icon: 'media-playback-start-symbolic'}),
        ]);

        menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        // Apps submenu
        const apps = new PopupMenu.PopupSubMenuMenuItem('Apps');
        for (const [name, id] of APPS) {
            const it = new PopupMenu.PopupMenuItem(name);
            it.connect('activate', () => this._launchApp(name, id));
            apps.menu.addMenuItem(it);
        }
        menu.addMenuItem(apps);

        menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        // Footer: pair + settings
        this._pairItem = new PopupMenu.PopupMenuItem('Pair TV (Allow on screen)');
        this._pairItem.connect('activate', () => this._pair());
        menu.addMenuItem(this._pairItem);
        this._pairStatus = new PopupMenu.PopupMenuItem('', {reactive: false, can_focus: false});
        this._pairStatus.add_style_class_name('ammonite-tv-pair-status');
        menu.addMenuItem(this._pairStatus);
        const settings = new PopupMenu.PopupMenuItem('Settings…');
        settings.connect('activate', () => this.openPreferences());
        menu.addMenuItem(settings);

        menu.actor.add_style_class_name('ammonite-tv-menu');
    }

    // ---------- status / refresh ----------

    _setStatus(text, state = 'unknown') {
        if (!this._statusLabel)
            return;
        this._statusLabel.text = text;
        for (const c of ['online', 'standby', 'unknown'])
            this._dot.remove_style_class_name(`ammonite-tv-dot-${c}`);
        this._dot.add_style_class_name(`ammonite-tv-dot-${state}`);
    }

    _notify(text) {
        Main.notify('TV Remote', text);
    }

    _updatePairStatus() {
        if (!this._pairStatus || !this._client)
            return;
        this._pairStatus.label.text = this._client.hasToken()
            ? 'Paired (token saved)'
            : 'Not paired yet';
    }

    async refresh() {
        const client = this._client;
        if (!client)
            return;
        this._updatePairStatus();
        try {
            const info = await client.fetchDeviceInfo();
            if (this._client !== client)
                return;
            this._nameLabel.text = info.name;
            const standby = info.powerState && /standby/i.test(info.powerState);
            this._setStatus(standby ? 'Standby' : 'Online', standby ? 'standby' : 'online');
        } catch (_e) {
            if (this._client !== client)
                return;
            this._setStatus('Standby / Offline', 'standby');
        }
        try {
            const [vol, mute] = await Promise.all([client.getVolume(), client.getMute()]);
            if (this._client !== client)
                return;
            this._volume = vol;
            this._muted = mute;
            if (this._pendingVolume === null)
                this._syncVolumeUi();
        } catch (_e) {
            // UPnP unavailable (TV off); leave last known values
        }
    }

    // ---------- volume ----------

    _syncVolumeUi() {
        if (this._volume === null)
            return;
        this._syncing = true;
        try {
            const v = this._volume / 100;
            if (this._indicator)
                this._indicator._slider.value = v;
            if (this._menuSlider)
                this._menuSlider.value = v;
        } finally {
            this._syncing = false;
        }
        this._volLabel.text = String(this._volume);
        const icon = this._muted
            ? 'audio-volume-muted-symbolic'
            : this._volume === 0
                ? 'audio-volume-low-symbolic'
                : this._volume < 50 ? 'audio-volume-medium-symbolic' : 'audio-volume-high-symbolic';
        this._muteIcon.icon_name = icon;
        if (this._indicator) {
            if (this._muted)
                this._indicator._slider.add_style_class_name('ammonite-tv-muted');
            else
                this._indicator._slider.remove_style_class_name('ammonite-tv-muted');
        }
    }

    _onSliderMoved(vol) {
        this._volume = Math.max(0, Math.min(100, vol));
        this._syncVolumeUi();
        this._queueVolume(this._volume);
    }

    _queueVolume(vol) {
        this._pendingVolume = vol;
        if (this._volumeDebounceId)
            GLib.source_remove(this._volumeDebounceId);
        this._volumeDebounceId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, VOLUME_DEBOUNCE_MS, () => {
            this._volumeDebounceId = 0;
            const v = this._pendingVolume;
            this._pendingVolume = null;
            if (v !== null)
                this._applyVolume(v);
            return GLib.SOURCE_REMOVE;
        });
    }

    async _applyVolume(v) {
        const client = this._client;
        if (!client)
            return;
        try {
            await client.setVolume(v);
            if (this._muted) {
                // Raising volume while muted: reflect TV state afterwards.
                this._muted = await client.getMute();
                this._syncVolumeUi();
            }
        } catch (e) {
            this._notify(`Could not set TV volume: ${e.message}`);
        }
    }

    onScroll(event) {
        const dir = scrollDirection(event);
        if (dir === 0)
            return Clutter.EVENT_PROPAGATE;
        const base = this._pendingVolume ?? this._volume ?? 0;
        const next = Math.max(0, Math.min(100, base + dir * SCROLL_STEP));
        this._volume = next;
        this._syncVolumeUi();
        this._queueVolume(next);
        return Clutter.EVENT_STOP;
    }

    async _toggleMute() {
        const client = this._client;
        if (!client)
            return;
        try {
            const mute = await client.getMute();
            await client.setMute(!mute);
            this._muted = !mute;
            this._syncVolumeUi();
        } catch (e) {
            this._notify(`Could not change TV mute: ${e.message}`);
        }
    }

    // ---------- actions ----------

    async _sendKey(key) {
        const client = this._client;
        if (!client)
            return;
        try {
            await client.sendKey(key);
        } catch (e) {
            this._notify(`${key}: ${e.message}`);
            this._updatePairStatus();
        }
    }

    _wake() {
        try {
            this._client.wakeOnLan(this._settings.get_string('tv-mac'));
            this._notify('Wake-on-LAN packet sent');
            this._later(6000, () => this.refresh());
        } catch (e) {
            this._notify(`Wake failed: ${e.message}`);
        }
    }

    async _launchApp(name, id) {
        try {
            await this._client.launchApp(id);
        } catch (e) {
            this._notify(`Could not launch ${name}: ${e.message}`);
        }
    }

    async _pair() {
        this._pairStatus.label.text = 'Pairing… press Allow on the TV';
        this._notify('Press Allow on the TV to pair this remote');
        try {
            await this._client.pair();
            this._notify('TV paired');
        } catch (e) {
            this._notify(`Pairing failed: ${e.message}`);
        }
        this._updatePairStatus();
    }
}
