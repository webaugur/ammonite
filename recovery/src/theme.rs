//! Follow the desktop's light/dark preference live (webaugur/ammonite#76).
//!
//! Two background threads keep a shared flag in sync with the system:
//!
//! * Signal thread: connects to the session bus, reads
//!   `org.freedesktop.appearance` `color-scheme` from the XDG desktop portal
//!   (`org.freedesktop.portal.Settings`: 1 = prefer dark, 2 = prefer light,
//!   0 = no preference) and then blocks on the portal's `SettingChanged`
//!   signal, so a flip of GNOME's Dark Style switch is applied at once.
//! * Poll thread: every couple of seconds re-reads the portal, and when the
//!   portal is unavailable or reports "no preference", reads
//!   `gsettings get org.gnome.desktop.interface color-scheme`. This covers
//!   missed signals and systems without a portal.
//!
//! If neither source answers, the previous default (dark) is kept. Nothing
//! here panics or blocks the UI thread.

use std::process::Command;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::thread;
use std::time::Duration;

use zbus::blocking::{Connection, Proxy};
use zbus::zvariant::{OwnedValue, Value};

const PORTAL_DEST: &str = "org.freedesktop.portal.Desktop";
const PORTAL_PATH: &str = "/org/freedesktop/portal/desktop";
const PORTAL_IFACE: &str = "org.freedesktop.portal.Settings";
const APPEARANCE_NS: &str = "org.freedesktop.appearance";
const COLOR_SCHEME: &str = "color-scheme";
const POLL_INTERVAL: Duration = Duration::from_secs(2);
const RETRY_INTERVAL: Duration = Duration::from_secs(5);

/// Shared flag: true when Recovery should draw the dark theme.
#[derive(Clone)]
pub struct SystemTheme {
    dark: Arc<AtomicBool>,
}

impl SystemTheme {
    /// Start watching the system preference. Returns immediately; the theme
    /// is dark until a background thread reports otherwise.
    pub fn start(ctx: egui::Context) -> Self {
        let theme = Self {
            dark: Arc::new(AtomicBool::new(true)),
        };
        let signals = theme.clone();
        let signal_ctx = ctx.clone();
        if let Err(e) = thread::Builder::new()
            .name("ammonite-recovery-theme-signal".into())
            .spawn(move || signals.run_signals(signal_ctx))
        {
            eprintln!("ammonite-recovery: theme signal watcher not started: {e}");
        }
        let poll = theme.clone();
        if let Err(e) = thread::Builder::new()
            .name("ammonite-recovery-theme-poll".into())
            .spawn(move || poll.run_poll(ctx))
        {
            eprintln!("ammonite-recovery: theme poller not started: {e}");
        }
        theme
    }

    pub fn is_dark(&self) -> bool {
        self.dark.load(Ordering::Relaxed)
    }

    fn set_dark(&self, dark: bool, ctx: &egui::Context) {
        if self.dark.swap(dark, Ordering::Relaxed) != dark {
            ctx.request_repaint();
        }
    }

    /// Apply a portal value; `None`/0 means "ask gsettings".
    fn apply_portal_value(&self, scheme: Option<u32>, ctx: &egui::Context) {
        let dark = match scheme {
            Some(1) => Some(true),
            Some(2) => Some(false),
            _ => gsettings_prefers_dark(),
        };
        if let Some(dark) = dark {
            self.set_dark(dark, ctx);
        }
    }

    fn run_signals(&self, ctx: egui::Context) {
        loop {
            if let Ok(conn) = connect_session_bus() {
                let _ = self.watch_portal(&conn, &ctx);
            }
            thread::sleep(RETRY_INTERVAL);
        }
    }

    fn watch_portal(&self, conn: &Connection, ctx: &egui::Context) -> zbus::Result<()> {
        let proxy = settings_proxy(conn)?;
        // Subscribe before the first read so no change is missed in between.
        let signals = proxy.receive_signal("SettingChanged")?;
        self.apply_portal_value(read_portal(&proxy), ctx);
        for msg in signals {
            let body = msg.body();
            if let Ok((ns, key, value)) = body.deserialize::<(String, String, OwnedValue)>() {
                if ns == APPEARANCE_NS && key == COLOR_SCHEME {
                    self.apply_portal_value(scheme_from_value(&value), ctx);
                }
            }
        }
        Ok(())
    }

    fn run_poll(&self, ctx: egui::Context) {
        loop {
            let scheme = connect_session_bus()
                .ok()
                .and_then(|conn| settings_proxy(&conn).ok())
                .and_then(|proxy| read_portal(&proxy));
            self.apply_portal_value(scheme, &ctx);
            thread::sleep(POLL_INTERVAL);
        }
    }
}

fn settings_proxy(conn: &Connection) -> zbus::Result<Proxy<'static>> {
    Proxy::new(conn, PORTAL_DEST, PORTAL_PATH, PORTAL_IFACE)
}

/// Session bus of the desktop user. The GUI normally runs as that user. If it
/// is ever started as root through pkexec/sudo and has no session bus of its
/// own, use the invoking user's bus at /run/user/<uid>/bus.
fn connect_session_bus() -> zbus::Result<Connection> {
    let have_own = std::env::var_os("DBUS_SESSION_BUS_ADDRESS").is_some()
        || std::env::var_os("XDG_RUNTIME_DIR")
            .map(|d| std::path::Path::new(&d).join("bus").exists())
            .unwrap_or(false);
    let invoking = ["PKEXEC_UID", "SUDO_UID"]
        .iter()
        .find_map(|k| std::env::var(k).ok())
        .filter(|u| !u.is_empty() && u.chars().all(|c| c.is_ascii_digit()));
    let builder = match (have_own, invoking) {
        (false, Some(uid)) => {
            let path = format!("/run/user/{uid}/bus");
            if std::path::Path::new(&path).exists() {
                zbus::blocking::connection::Builder::address(format!("unix:path={path}").as_str())?
            } else {
                zbus::blocking::connection::Builder::session()?
            }
        }
        _ => zbus::blocking::connection::Builder::session()?,
    };
    builder.method_timeout(Duration::from_secs(5)).build()
}

/// Unwrap nested variants and return the portal color-scheme number.
fn scheme_from_value(value: &Value<'_>) -> Option<u32> {
    match value {
        Value::U32(n) => Some(*n),
        Value::Value(inner) => scheme_from_value(inner),
        _ => None,
    }
}

fn read_portal(proxy: &Proxy<'_>) -> Option<u32> {
    // ReadOne is xdg-desktop-portal >= 1.15; older portals only have Read,
    // which wraps the value in one more variant.
    if let Ok(v) = proxy.call::<_, _, OwnedValue>("ReadOne", &(APPEARANCE_NS, COLOR_SCHEME)) {
        if let Some(n) = scheme_from_value(&v) {
            return Some(n);
        }
    }
    proxy
        .call::<_, _, OwnedValue>("Read", &(APPEARANCE_NS, COLOR_SCHEME))
        .ok()
        .and_then(|v| scheme_from_value(&v))
}

/// `gsettings get org.gnome.desktop.interface color-scheme`:
/// 'prefer-dark' => dark, 'prefer-light' => light, 'default' => light.
/// None when gsettings is missing or the key does not exist.
pub fn gsettings_prefers_dark() -> Option<bool> {
    let out = Command::new("gsettings")
        .args(["get", "org.gnome.desktop.interface", "color-scheme"])
        .output()
        .ok()?;
    if !out.status.success() {
        return None;
    }
    parse_gsettings(&String::from_utf8_lossy(&out.stdout))
}

pub fn parse_gsettings(text: &str) -> Option<bool> {
    match text.trim().trim_matches('\'') {
        "prefer-dark" => Some(true),
        "prefer-light" | "default" => Some(false),
        _ => None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_gsettings_values() {
        assert_eq!(parse_gsettings("'prefer-dark'\n"), Some(true));
        assert_eq!(parse_gsettings("'prefer-light'\n"), Some(false));
        assert_eq!(parse_gsettings("'default'\n"), Some(false));
        assert_eq!(parse_gsettings(""), None);
    }

    #[test]
    fn unwraps_nested_variants() {
        let inner = Value::U32(1);
        let once = Value::Value(Box::new(inner.clone()));
        let twice = Value::Value(Box::new(once.clone()));
        assert_eq!(scheme_from_value(&inner), Some(1));
        assert_eq!(scheme_from_value(&once), Some(1));
        assert_eq!(scheme_from_value(&twice), Some(1));
        assert_eq!(scheme_from_value(&Value::Str("x".into())), None);
    }
}
