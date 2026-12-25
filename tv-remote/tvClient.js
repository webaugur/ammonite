// Ammonite TV Remote: async Samsung Tizen TV client (Soup 3 + Gio, no shell-outs).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Protocols (see IndianaDell docs/samsung-un32m4500.md):
//   REST  http://<host>:<restPort>/api/v2/            device info, app launch
//   UPnP  http://<host>:<upnpPort>/upnp/control/RenderingControl1   volume/mute
//   WSS   wss://<host>:<wsPort>/api/v2/channels/samsung.remote.control  keys
//   WOL   UDP broadcast magic packet

import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Soup from 'gi://Soup?version=3.0';

const UPNP_SERVICE = 'urn:schemas-upnp-org:service:RenderingControl:1';
const HTTP_TIMEOUT_S = 4;
const WS_CONNECT_TIMEOUT_MS = 8000;
const WS_IDLE_CLOSE_MS = 20000;
const WS_PAIR_TIMEOUT_MS = 35000;

export const DEFAULTS = {
    host: '10.0.0.31',
    mac: '64:1C:B0:1E:29:20',
    wsPort: 8002,
    restPort: 8001,
    upnpPort: 9197,
    tokenFile: '~/.config/indianadell/samsungtv.token',
    clientName: 'Ammonite TV Remote',
};

export function expandPath(path) {
    if (!path)
        return path;
    if (path === '~')
        return GLib.get_home_dir();
    if (path.startsWith('~/'))
        return GLib.build_filenamev([GLib.get_home_dir(), path.slice(2)]);
    return path;
}

function decodeEntities(s) {
    return String(s ?? '')
        .replace(/&apos;/g, "'")
        .replace(/&quot;/g, '"')
        .replace(/&lt;/g, '<')
        .replace(/&gt;/g, '>')
        .replace(/&#(\d+);/g, (_m, n) => String.fromCodePoint(Number(n)))
        .replace(/&amp;/g, '&');
}

function xmlEscape(s) {
    return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
}

export function parseMac(mac) {
    const hex = String(mac ?? '').replace(/[^0-9a-fA-F]/g, '');
    if (hex.length !== 12)
        throw new Error(`Invalid MAC address: ${mac}`);
    const bytes = [];
    for (let i = 0; i < 12; i += 2)
        bytes.push(parseInt(hex.slice(i, i + 2), 16));
    return bytes;
}

export function magicPacket(mac) {
    const m = parseMac(mac);
    const pkt = new Uint8Array(6 + 16 * 6);
    pkt.fill(0xff, 0, 6);
    for (let i = 0; i < 16; i++)
        pkt.set(m, 6 + i * 6);
    return pkt;
}

// Directed subnet broadcasts from the kernel routing table (/proc/net/route:
// little-endian hex Destination and Mask per route).
export function subnetBroadcasts() {
    const out = new Set();
    try {
        const [ok, data] = GLib.file_get_contents('/proc/net/route');
        if (!ok)
            return [];
        const text = new TextDecoder().decode(data);
        for (const line of text.split('\n').slice(1)) {
            const f = line.trim().split(/\s+/);
            if (f.length < 8)
                continue;
            const dest = parseInt(f[1], 16) >>> 0;
            const mask = parseInt(f[7], 16) >>> 0;
            if (!mask || mask === 0xffffffff)
                continue;
            const bcast = (dest | (~mask >>> 0)) >>> 0;
            out.add([bcast & 0xff, (bcast >>> 8) & 0xff, (bcast >>> 16) & 0xff, (bcast >>> 24) & 0xff].join('.'));
        }
    } catch (_e) {
        // global broadcast is still sent
    }
    out.delete('255.255.255.255');
    return [...out];
}

export class TvClient {
    constructor(opts = {}) {
        this._opts = {...DEFAULTS, ...opts};
        this._session = new Soup.Session({timeout: HTTP_TIMEOUT_S});
        this._cancellable = new Gio.Cancellable();
        this._ws = null;
        this._wsReady = false;
        this._wsConnecting = null;
        this._idleId = 0;
        this._destroyed = false;
        this.onTokenSaved = null;
        this.onPairingNeeded = null;
    }

    updateOptions(opts) {
        const before = JSON.stringify(this._opts);
        this._opts = {...this._opts, ...opts};
        if (JSON.stringify(this._opts) !== before)
            this.closeWebSocket();
    }

    get options() {
        return {...this._opts};
    }

    destroy() {
        this._destroyed = true;
        this.closeWebSocket();
        try {
            this._cancellable.cancel();
        } catch (_e) {}
        try {
            this._session.abort();
        } catch (_e) {}
    }

    // ---------- HTTP helpers ----------

    _send(msg) {
        return new Promise((resolve, reject) => {
            if (this._destroyed) {
                reject(new Error('client destroyed'));
                return;
            }
            this._session.send_and_read_async(msg, GLib.PRIORITY_DEFAULT, this._cancellable,
                (session, res) => {
                    try {
                        const bytes = session.send_and_read_finish(res);
                        const status = msg.get_status();
                        const text = new TextDecoder().decode(bytes.get_data() ?? new Uint8Array());
                        resolve({status, text});
                    } catch (e) {
                        reject(e);
                    }
                });
        });
    }

    async fetchDeviceInfo() {
        const {host, restPort} = this._opts;
        const msg = Soup.Message.new('GET', `http://${host}:${restPort}/api/v2/`);
        const {status, text} = await this._send(msg);
        if (status !== 200)
            throw new Error(`HTTP ${status}`);
        const json = JSON.parse(text);
        const dev = json.device ?? {};
        return {
            online: true,
            name: decodeEntities(dev.name ?? json.name ?? 'Samsung TV'),
            modelName: dev.modelName ?? '',
            powerState: dev.PowerState ?? null,
            wifiMac: dev.wifiMac ?? null,
            raw: json,
        };
    }

    async launchApp(appId) {
        const {host, restPort} = this._opts;
        const msg = Soup.Message.new('POST',
            `http://${host}:${restPort}/api/v2/applications/${encodeURIComponent(appId)}`);
        const {status, text} = await this._send(msg);
        if (status < 200 || status >= 300)
            throw new Error(`HTTP ${status}`);
        return text.trim();
    }

    // ---------- UPnP RenderingControl ----------

    async _soap(action, args = {}) {
        const {host, upnpPort} = this._opts;
        const argXml = Object.entries(args)
            .map(([k, v]) => `<${k}>${xmlEscape(v)}</${k}>`).join('');
        const body = '<?xml version="1.0"?>' +
            '<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" ' +
            's:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body>' +
            `<u:${action} xmlns:u="${UPNP_SERVICE}">${argXml}</u:${action}>` +
            '</s:Body></s:Envelope>';
        const msg = Soup.Message.new('POST', `http://${host}:${upnpPort}/upnp/control/RenderingControl1`);
        msg.get_request_headers().append('Content-Type', 'text/xml; charset="utf-8"');
        msg.get_request_headers().append('SOAPAction', `"${UPNP_SERVICE}#${action}"`);
        msg.set_request_body_from_bytes('text/xml; charset="utf-8"',
            new GLib.Bytes(new TextEncoder().encode(body)));
        const {status, text} = await this._send(msg);
        if (status !== 200)
            throw new Error(`UPnP ${action}: HTTP ${status}`);
        return text;
    }

    async getVolume() {
        const xml = await this._soap('GetVolume', {InstanceID: 0, Channel: 'Master'});
        const m = xml.match(/<CurrentVolume>\s*(\d+)\s*<\/CurrentVolume>/);
        if (!m)
            throw new Error('UPnP GetVolume: no CurrentVolume');
        return Number(m[1]);
    }

    async setVolume(n) {
        const v = Math.max(0, Math.min(100, Math.round(n)));
        await this._soap('SetVolume', {InstanceID: 0, Channel: 'Master', DesiredVolume: v});
        return v;
    }

    async getMute() {
        const xml = await this._soap('GetMute', {InstanceID: 0, Channel: 'Master'});
        const m = xml.match(/<CurrentMute>\s*([01]|true|false)\s*<\/CurrentMute>/i);
        if (!m)
            throw new Error('UPnP GetMute: no CurrentMute');
        return m[1] === '1' || m[1].toLowerCase() === 'true';
    }

    async setMute(mute) {
        await this._soap('SetMute', {InstanceID: 0, Channel: 'Master', DesiredMute: mute ? 1 : 0});
        return Boolean(mute);
    }

    // ---------- token ----------

    get tokenPath() {
        return expandPath(this._opts.tokenFile);
    }

    readToken() {
        try {
            const [ok, data] = GLib.file_get_contents(this.tokenPath);
            if (!ok)
                return null;
            const t = new TextDecoder().decode(data).trim();
            return t || null;
        } catch (_e) {
            return null;
        }
    }

    hasToken() {
        return this.readToken() !== null;
    }

    saveToken(token) {
        const path = this.tokenPath;
        const dir = GLib.path_get_dirname(path);
        GLib.mkdir_with_parents(dir, 0o700);
        if (!GLib.file_test(dir, GLib.FileTest.IS_DIR))
            throw new Error(`Cannot create ${dir}`);
        const file = Gio.File.new_for_path(path);
        file.replace_contents(`${token}\n`, null, false,
            Gio.FileCreateFlags.PRIVATE | Gio.FileCreateFlags.REPLACE_DESTINATION, null);
        try {
            file.set_attribute_uint32('unix::mode', 0o600, Gio.FileQueryInfoFlags.NONE, null);
        } catch (_e) {}
    }

    // ---------- WSS remote ----------

    _wsUrl(withToken = true) {
        const {host, wsPort, clientName} = this._opts;
        const name = GLib.base64_encode(new TextEncoder().encode(clientName || DEFAULTS.clientName));
        let url = `wss://${host}:${wsPort}/api/v2/channels/samsung.remote.control?name=${encodeURIComponent(name)}`;
        const token = withToken ? this.readToken() : null;
        if (token)
            url += `&token=${encodeURIComponent(token)}`;
        return url;
    }

    closeWebSocket() {
        this._clearIdle();
        const ws = this._ws;
        this._ws = null;
        this._wsReady = false;
        if (ws) {
            try {
                ws.close(Soup.WebsocketCloseCode.NORMAL, null);
            } catch (_e) {}
        }
    }

    _clearIdle() {
        if (this._idleId) {
            GLib.source_remove(this._idleId);
            this._idleId = 0;
        }
    }

    _armIdle() {
        this._clearIdle();
        this._idleId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, WS_IDLE_CLOSE_MS, () => {
            this._idleId = 0;
            this.closeWebSocket();
            return GLib.SOURCE_REMOVE;
        });
    }

    _wsOpen() {
        return Boolean(this._ws) && this._ws.get_state() === Soup.WebsocketState.OPEN && this._wsReady;
    }

    // Connect and wait for ms.channel.connect. Resolves when authorized.
    _connectWs({pairing = false} = {}) {
        if (this._wsOpen())
            return Promise.resolve(this._ws);
        if (this._wsConnecting)
            return this._wsConnecting;

        this._wsConnecting = new Promise((resolve, reject) => {
            const msg = Soup.Message.new('GET', this._wsUrl(!pairing));
            msg.connect('accept-certificate', () => true);
            let settled = false;
            let conn = null;
            let timeoutId = 0;
            const done = () => {
                if (timeoutId) {
                    GLib.source_remove(timeoutId);
                    timeoutId = 0;
                }
                this._wsConnecting = null;
            };
            const fail = err => {
                if (settled)
                    return;
                settled = true;
                done();
                reject(err);
            };
            const succeed = () => {
                if (settled)
                    return;
                settled = true;
                done();
                resolve(conn);
            };
            timeoutId = GLib.timeout_add(GLib.PRIORITY_DEFAULT,
                pairing ? WS_PAIR_TIMEOUT_MS : WS_CONNECT_TIMEOUT_MS, () => {
                    timeoutId = 0;
                    if (!settled) {
                        this._wsReady = false;
                        if (conn) {
                            try {
                                conn.close(Soup.WebsocketCloseCode.NORMAL, null);
                            } catch (_e) {}
                        }
                        fail(new Error(pairing
                            ? 'Pairing timed out (press Allow on the TV)'
                            : 'TV remote connection timed out'));
                    }
                    return GLib.SOURCE_REMOVE;
                });

            this._session.websocket_connect_async(msg, null, null, GLib.PRIORITY_DEFAULT,
                this._cancellable, (session, res) => {
                    try {
                        conn = session.websocket_connect_finish(res);
                    } catch (e) {
                        fail(new Error(`TV remote connection failed: ${e.message}`));
                        return;
                    }
                    if (settled || this._destroyed) {
                        try {
                            conn.close(Soup.WebsocketCloseCode.NORMAL, null);
                        } catch (_e) {}
                        return;
                    }
                    this._ws = conn;
                    this._wsReady = false;
                    conn.connect('message', (_c, _type, bytes) => {
                        let data;
                        try {
                            data = JSON.parse(new TextDecoder().decode(bytes.get_data()));
                        } catch (_e) {
                            return;
                        }
                        const event = data?.event;
                        if (event === 'ms.channel.connect') {
                            const token = data?.data?.token;
                            if (token) {
                                try {
                                    this.saveToken(String(token));
                                    this.onTokenSaved?.(String(token));
                                } catch (e) {
                                    console.warn(`Ammonite TV Remote: could not save token: ${e.message}`);
                                }
                            }
                            this._wsReady = true;
                            succeed();
                            this._armIdle();
                        } else if (event === 'ms.channel.unauthorized' || event === 'ms.channel.timeOut') {
                            this.onPairingNeeded?.();
                            fail(new Error('TV did not authorize this remote; use Pair TV'));
                            this.closeWebSocket();
                        }
                    });
                    conn.connect('closed', () => {
                        if (this._ws === conn) {
                            this._ws = null;
                            this._wsReady = false;
                        }
                        fail(new Error('TV closed the remote connection; use Pair TV if not paired'));
                    });
                    conn.connect('error', (_c, e) => fail(e));
                });
        });
        return this._wsConnecting;
    }

    async sendKey(keyName) {
        await this._connectWs();
        if (!this._wsOpen())
            throw new Error('TV remote connection is not ready');
        const payload = {
            method: 'ms.remote.control',
            params: {
                Cmd: 'Click',
                DataOfCmd: keyName,
                Option: 'false',
                TypeOfRemote: 'SendRemoteKey',
            },
        };
        this._ws.send_text(JSON.stringify(payload));
        this._armIdle();
    }

    // Connect without a token so the TV shows its Allow prompt; saves the token.
    async pair() {
        this.closeWebSocket();
        await this._connectWs({pairing: true});
        return this.hasToken();
    }

    // ---------- Wake-on-LAN ----------

    wakeOnLan(mac = this._opts.mac) {
        const pkt = magicPacket(mac);
        const socket = new Gio.Socket({
            family: Gio.SocketFamily.IPV4,
            type: Gio.SocketType.DATAGRAM,
            protocol: Gio.SocketProtocol.UDP,
        });
        socket.set_broadcast(true);
        const targets = ['255.255.255.255', ...subnetBroadcasts()];
        let sent = 0;
        const errors = [];
        try {
            for (const addr of targets) {
                for (const port of [9, 7]) {
                    try {
                        const dest = new Gio.InetSocketAddress({
                            address: Gio.InetAddress.new_from_string(addr),
                            port,
                        });
                        socket.send_to(dest, pkt, null);
                        sent++;
                    } catch (e) {
                        errors.push(`${addr}:${port}: ${e.message}`);
                    }
                }
            }
        } finally {
            socket.close();
        }
        if (sent === 0)
            throw new Error(`Wake-on-LAN failed: ${errors.join('; ')}`);
        return {sent, targets};
    }
}
