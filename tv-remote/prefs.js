// Ammonite TV Remote preferences.
// SPDX-License-Identifier: GPL-3.0-or-later

import Adw from 'gi://Adw';
import Gio from 'gi://Gio';
import Gtk from 'gi://Gtk';

import {ExtensionPreferences} from 'resource:///org/gnome/Shell/Extensions/js/extensions/prefs.js';

export default class SamsungTvRemotePreferences extends ExtensionPreferences {
    fillPreferencesWindow(window) {
        const settings = this.getSettings();
        window.set_default_size(560, 640);

        const page = new Adw.PreferencesPage({
            title: 'TV Remote',
            icon_name: 'video-display-symbolic',
        });
        window.add(page);

        const tv = new Adw.PreferencesGroup({
            title: 'Samsung TV',
            description: 'Defaults match the lab Samsung UN32M4500.',
        });
        page.add(tv);

        const entry = (key, title, subtitle = null) => {
            const row = new Adw.EntryRow({title});
            if (subtitle)
                row.set_tooltip_text(subtitle);
            settings.bind(key, row, 'text', Gio.SettingsBindFlags.DEFAULT);
            tv.add(row);
            return row;
        };
        const spin = (key, title) => {
            const row = new Adw.SpinRow({
                title,
                adjustment: new Gtk.Adjustment({
                    lower: 1,
                    upper: 65535,
                    step_increment: 1,
                    page_increment: 10,
                }),
            });
            settings.bind(key, row, 'value', Gio.SettingsBindFlags.DEFAULT);
            tv.add(row);
            return row;
        };

        entry('tv-host', 'TV IP address');
        entry('tv-mac', 'TV MAC address (Wake-on-LAN)');
        spin('ws-port', 'Remote port (WSS)');
        spin('rest-port', 'REST port (status, apps)');
        spin('upnp-port', 'UPnP port (volume, mute)');
        entry('token-file', 'Pairing token file');
        entry('client-name', 'Client name shown on the TV');

        const panel = new Adw.PreferencesGroup({title: 'Top Panel'});
        page.add(panel);
        const sliderRow = new Adw.SwitchRow({
            title: 'Show volume slider in the panel',
            subtitle: 'Compact horizontal TV volume slider beside the TV icon',
        });
        settings.bind('show-panel-slider', sliderRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        panel.add(sliderRow);
    }
}
