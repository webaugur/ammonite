#!/usr/bin/python3
import json
import os
import subprocess
import sys
import tempfile
import unittest
from importlib.machinery import SourceFileLoader
from pathlib import Path
from unittest import mock

sys.dont_write_bytecode = True
SRC = Path(__file__).resolve().parent
H = SourceFileLoader("brave_system", str(SRC / "ammonite-brave-system")).load_module()
U = SourceFileLoader("brave_user", str(SRC / "ammonite-brave")).load_module()

POLICY = """brave-browser:
  Installed: (none)
  Candidate: 1.101.68
  Version table:
     1.101.68 500
        500 https://brave-browser-apt-release.s3.brave.com stable/main amd64 Packages
"""


class Settings:
    def __init__(self, values):
        self.values = list(values)
        self.writes = 0

    def is_writable(self, key):
        return True

    def get_strv(self, key):
        return list(self.values)

    def set_strv(self, key, values):
        self.values = list(values)
        self.writes += 1


class BraveTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        H.ROOT = self.root
        U.H = H
        share = H.p("/usr/share/ammonite-brave")
        share.mkdir(parents=True)
        for n in ["brave-browser-archive-keyring.gpg", "brave-browser-release.sources", "web-browser.svg"]:
            (share / n).write_bytes((SRC / n).read_bytes())
        H.p("/usr/share/applications").mkdir(parents=True)
        H.p("/etc/skel/Desktop").mkdir(parents=True)
        self.installed = False
        self.owner = ""
        self.patches = [
            mock.patch.object(H, "installed", side_effect=lambda: self.installed),
            mock.patch.object(H, "owner", side_effect=lambda path: self.owner),
        ]
        for x in self.patches:
            x.start()

    def tearDown(self):
        for x in self.patches:
            x.stop()
        self.tmp.cleanup()

    def mark_installed(self):
        self.installed = True
        H.p("/usr/share/applications/brave-browser.desktop").write_text(
            "[Desktop Entry]\nType=Application\nName=Brave\nIcon=brave-browser\n")
        icon = H.p("/opt/brave.com/brave/product_logo_256.png")
        icon.parent.mkdir(parents=True, exist_ok=True)
        icon.write_bytes(b"test")

    def test_repo_fresh_existing_and_removal(self):
        H.setup_repo()
        src = H.p("/etc/apt/sources.list.d/brave-browser-release.sources")
        key = H.p("/usr/share/keyrings/brave-browser-archive-keyring.gpg")
        self.assertEqual(src.read_bytes(), (SRC / "brave-browser-release.sources").read_bytes())
        self.assertEqual(key.read_bytes(), (SRC / "brave-browser-archive-keyring.gpg").read_bytes())
        H.setup_repo()
        self.owner = "brave-keyring: /usr/share/keyrings/brave-browser-archive-keyring.gpg"
        H.remove_integration()
        self.assertFalse(src.exists())
        self.assertTrue(key.exists())

    def test_preserve_existing_repository(self):
        d = H.p("/etc/apt/sources.list.d")
        d.mkdir(parents=True)
        old = d / "custom.list"
        old.write_text("deb https://brave-browser-apt-release.s3.brave.com stable main\n")
        H.setup_repo()
        self.assertFalse((d / "brave-browser-release.sources").exists())
        H.remove_integration()
        self.assertTrue(old.exists())

    def test_mime_defaults_and_restore(self):
        mime = H.p("/etc/xdg/mimeapps.list")
        mime.parent.mkdir(parents=True)
        original = ("[Default Applications]\napplication/x-desktop=ammonite-launch-desktop.desktop\n"
                    "text/html=google-chrome.desktop\n\n[Added Associations]\ntext/plain=editor.desktop;\n")
        mime.write_text(original)
        user = self.root / "home/.config/mimeapps.list"
        user.parent.mkdir(parents=True)
        user.write_text("[Default Applications]\ntext/html=google-chrome.desktop\n")
        H.sync_system()
        self.assertEqual(mime.read_text(), original)
        self.mark_installed()
        H.sync_system()
        for key in H.MIMES:
            self.assertEqual(H.mime_get(mime.read_text(), key), "brave-browser.desktop")
        self.assertIn("application/x-desktop=ammonite-launch-desktop.desktop", mime.read_text())
        self.assertIn("[Added Associations]\ntext/plain=editor.desktop;", mime.read_text())
        self.assertEqual(user.read_text(), "[Default Applications]\ntext/html=google-chrome.desktop\n")
        self.assertEqual(H.parse_desktop(H.p("/usr/share/applications/ammonite-brave.desktop"))["Icon"],
                         "/opt/brave.com/brave/product_logo_256.png")
        self.installed = False
        H.sync_system()
        self.assertEqual(H.mime_get(mime.read_text(), "text/html"), "google-chrome.desktop")
        self.assertIsNone(H.mime_get(mime.read_text(), "x-scheme-handler/http"))

    def test_install_commands_and_failures(self):
        calls = []
        policy = [POLICY]
        fail = [False]

        def fake(cmd, **kw):
            calls.append(cmd)
            if cmd[0] == "/usr/bin/apt-cache":
                return subprocess.CompletedProcess(cmd, 0, stdout=policy[0])
            if cmd[0] == "/usr/bin/apt-get" and "install" in cmd:
                if fail[0]:
                    return subprocess.CompletedProcess(cmd, 100)
                self.mark_installed()
            return subprocess.CompletedProcess(cmd, 0)

        with mock.patch.object(H.subprocess, "run", side_effect=fake):
            policy[0] = POLICY.replace("brave-browser-apt-release.s3.brave.com", "example.invalid")
            with self.assertRaises(SystemExit):
                H.install()
            self.assertFalse(any("install" in c for c in calls))
            policy[0] = POLICY
            fail[0] = True
            with self.assertRaises(SystemExit):
                H.install()
            self.assertFalse(self.installed)
            fail[0] = False
            H.install()
            self.assertTrue(self.installed)
        self.assertEqual(H.mime_get(H.p("/etc/xdg/mimeapps.list").read_text(), "x-scheme-handler/https"),
                         "brave-browser.desktop")

    def test_user_desktop_and_favorites(self):
        home = self.root / "home"
        home.mkdir()
        settings = Settings(["files.desktop", "custom.desktop"])
        env = {"HOME": str(home), "XDG_STATE_HOME": str(home / "state"),
               "XDG_CONFIG_HOME": str(home / ".config")}
        with mock.patch.dict(os.environ, env), mock.patch.object(U.os, "geteuid", return_value=1000), \
             mock.patch.object(U, "set_custom_icon"):
            U.sync_user(settings)
            desktop = home / "Desktop/Brave.desktop"
            self.assertEqual(H.parse_desktop(desktop)["Icon"], "/usr/share/ammonite-brave/web-browser.svg")
            self.assertEqual(settings.values, ["files.desktop", "custom.desktop", U.INSTALLER_ID])
            self.mark_installed()
            U.sync_user(settings)
            self.assertEqual(H.parse_desktop(desktop)["Icon"], "/opt/brave.com/brave/product_logo_256.png")
            self.assertEqual(settings.values, ["files.desktop", "custom.desktop", U.BRAVE_ID])
            desktop.unlink()
            settings.values.remove(U.BRAVE_ID)
            U.sync_user(settings)
            self.assertFalse(desktop.exists())
            self.assertEqual(settings.values, ["files.desktop", "custom.desktop"])
            self.installed = False
            U.sync_user(settings)
            self.assertEqual(settings.values, ["files.desktop", "custom.desktop"])

    def test_launcher_opens_installed_or_installs(self):
        home = self.root / "home"
        home.mkdir()
        with mock.patch.dict(os.environ, {"HOME": str(home), "XDG_STATE_HOME": str(home / "state")}), \
             mock.patch.object(U, "sync_user"), mock.patch.object(U, "open_brave") as op, \
             mock.patch.object(U, "run_install", return_value=1) as ins, \
             mock.patch.object(sys, "argv", ["ammonite-brave"]):
            self.assertEqual(U.main(), 1)
            op.assert_not_called()
            ins.return_value = 0
            self.assertEqual(U.main(), 0)
            op.assert_called_once()
            self.mark_installed()
            ins.reset_mock()
            self.assertEqual(U.main(), 0)
            ins.assert_not_called()

    def test_privilege_selection(self):
        with mock.patch.object(U.Path, "read_text", return_value="root=ZFS=rpool/ROOT/ammonite"):
            self.assertEqual(U.privilege_command(), (["/usr/bin/pkexec", U.HELPER, "install"], False))
        real_is_file = U.Path.is_file

        def is_file(path):
            if str(path) == "/etc/sudoers.d/90-ammonite-live":
                return True
            return real_is_file(path)

        with mock.patch.object(U.Path, "read_text", return_value="rd.live.image quiet"), \
             mock.patch.object(U.Path, "is_file", is_file), \
             mock.patch.object(U.subprocess, "run", return_value=subprocess.CompletedProcess([], 0)):
            cmd, live = U.privilege_command()
            self.assertTrue(live)
            self.assertEqual(cmd[:3], ["/usr/bin/sudo", "-n", "--"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
