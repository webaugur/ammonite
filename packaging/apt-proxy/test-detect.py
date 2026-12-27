#!/usr/bin/python3
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
import unittest

DETECT = os.environ.get(
    "AMMONITE_APT_DETECT",
    str(Path(__file__).resolve().parent / "detect"))

# Record every connection attempt made by the detector, and optionally simulate
# an unreachable LAN host, without changing the shipped script.
WRAPPER = r"""
import json, os, runpy, socket, sys
log = os.environ["TEST_CONNECTIONS"]
original = socket.socket.connect
def connect(self, address):
    with open(log, "a") as f:
        f.write(json.dumps(list(address)) + "\n")
    if os.environ.get("TEST_BLACKHOLE") and address[0] != "127.0.0.1":
        raise socket.timeout("simulated timeout")
    return original(self, address)
socket.socket.connect = connect
sys.argv = [sys.argv[1]]
runpy.run_path(sys.argv[0], run_name="__main__")
"""


def listener(host, port=0):
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((host, port))
    s.listen(16)
    return s


def lan_address():
    data = json.loads(subprocess.check_output(["ip", "-j", "-4", "addr", "show", "up"]))
    import ipaddress
    nets = [ipaddress.IPv4Network(n) for n in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")]
    for iface in data:
        if "LOOPBACK" in iface.get("flags", []):
            continue
        for a in iface.get("addr_info", []):
            ip = ipaddress.IPv4Address(a["local"])
            if any(ip in n for n in nets):
                return str(ip)
    raise RuntimeError("test requires a private IPv4 address on this host")


def record(address, port, protocol="IPv4", event="=", service="_apt_proxy._tcp"):
    return f"{event};eth0;{protocol};APT Cache;{service};local;cache.local;{address};{port};"


class DetectTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lan = lan_address()

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="ammonite-apt-test-")
        self.addCleanup(self.tmp.cleanup)
        self.dir = Path(self.tmp.name)
        self.bin = self.dir / "bin"
        self.bin.mkdir()
        self.calls = self.dir / "browse-calls"
        self.connections = self.dir / "connections"
        self.sockets = []
        self.addCleanup(lambda: [s.close() for s in self.sockets])
        self.set_interfaces([self.iface(self.lan)])
        self.set_browse([])

    def listen(self, host, port=0):
        s = listener(host, port)
        self.sockets.append(s)
        return s.getsockname()[1]

    def closed_port(self):
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.bind((self.lan, 0))
            return s.getsockname()[1]

    def iface(self, address, name="eth0", flags=None, state="UP"):
        return {"ifname": name, "flags": flags or ["UP", "LOWER_UP"],
                "operstate": state,
                "addr_info": [{"family": "inet", "local": address}]}

    def script(self, name, body):
        p = self.bin / name
        p.write_text("#!/usr/bin/python3 -I\n" + body)
        p.chmod(0o755)

    def set_interfaces(self, interfaces):
        self.script("ip", "print(" + repr(json.dumps(interfaces)) + ")\n")

    def set_browse(self, lines, mode=""):
        body = (
            "import sys, time\n"
            f"open({str(self.calls)!r}, 'a').write(' '.join(sys.argv[1:]) + '\\n')\n"
            f"print({chr(10).join(lines)!r}, flush=True)\n"
        )
        if mode == "fail":
            body += "sys.exit(1)\n"
        elif mode == "timeout":
            body += "time.sleep(30)\n"
        self.script("avahi-browse", body)

    def run_detect(self, expected, blackhole=False, limit=4):
        env = dict(os.environ)
        env["PATH"] = str(self.bin) + ":/usr/bin:/bin"
        env["TEST_CONNECTIONS"] = str(self.connections)
        if blackhole:
            env["TEST_BLACKHOLE"] = "1"
        start = time.monotonic()
        p = subprocess.run(
            ["/usr/bin/python3", "-I", "-c", WRAPPER, DETECT],
            env=env, text=True, capture_output=True, timeout=8)
        elapsed = time.monotonic() - start
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertEqual(p.stderr, "")
        self.assertEqual(p.stdout, expected + "\n")
        self.assertLess(elapsed, limit)
        return self.connection_list()

    def connection_list(self):
        if not self.connections.exists():
            return []
        return [json.loads(x) for x in self.connections.read_text().splitlines()]

    def test_local_cache(self):
        self.listen("127.0.0.1", 3142)
        self.set_interfaces([self.iface("8.8.8.8")])
        self.run_detect("http://127.0.0.1:3142")
        self.assertFalse(self.calls.exists())

    def test_public_advertisement_rejected(self):
        self.set_browse([record("8.8.8.8", 3142), record("1.1.1.1", 3142)])
        connections = self.run_detect("DIRECT")
        self.assertEqual(connections, [["127.0.0.1", 3142]])
        self.assertEqual(self.calls.read_text().strip(), "-rtpk _apt_proxy._tcp")

    def test_lan_cache(self):
        port = self.listen(self.lan)
        self.set_browse([record("8.8.8.8", port), record(self.lan, port)])
        connections = self.run_detect(f"http://{self.lan}:{port}")
        self.assertEqual(connections, [["127.0.0.1", 3142], [self.lan, port]])

    def test_unreachable_lan_cache(self):
        self.set_browse([record(self.lan, self.closed_port())])
        self.run_detect("DIRECT", limit=2)

    def test_blackholed_lan_cache(self):
        self.set_browse([record(self.lan, 3142)])
        self.run_detect("DIRECT", blackhole=True, limit=2)

    def test_unreachable_then_reachable(self):
        port = self.listen(self.lan)
        self.set_browse([record(self.lan, self.closed_port()), record(self.lan, port)])
        self.run_detect(f"http://{self.lan}:{port}")

    def test_public_only_host(self):
        self.set_interfaces([
            self.iface("127.0.0.1", "lo", ["LOOPBACK", "UP", "LOWER_UP"]),
            self.iface("8.8.8.8")])
        self.set_browse([record(self.lan, 3142)])
        self.run_detect("DIRECT")
        self.assertFalse(self.calls.exists())

    def test_inactive_private_interfaces(self):
        self.set_interfaces([
            self.iface("192.168.1.2", flags=["UP", "NO-CARRIER"], state="DOWN"),
            self.iface("10.1.1.2", flags=["LOWER_UP"]),
            self.iface("169.254.1.2")])
        self.run_detect("DIRECT")
        self.assertFalse(self.calls.exists())

    def test_rejected_addresses_and_records(self):
        bad = ["169.254.1.1", "127.0.0.1", "0.0.0.0", "100.64.0.1",
               "172.15.255.255", "172.32.0.1", "192.167.1.1", "192.169.1.1",
               "224.0.0.1", "255.255.255.255", "10.0.0.256", "010.0.0.1",
               "10.0.0", "10.0.0.1.2", "cache.local", "::1", "fd00::1",
               "::ffff:10.0.0.1", " 10.0.0.1", "10.0.0.1/path", ""]
        lines = [record(a, 3142) for a in bad]
        lines += [record(self.lan, p) for p in ("0", "65536", "-1", "abc", "")]
        lines += [
            record(self.lan, 3142, protocol="IPv6"),
            record(self.lan, 3142, event="+"),
            record(self.lan, 3142, service="_http._tcp"),
            "=;malformed", "garbage"]
        self.set_browse(lines)
        connections = self.run_detect("DIRECT")
        self.assertEqual(connections, [["127.0.0.1", 3142]])

    def test_private_range_boundaries(self):
        import runpy
        private = runpy.run_path(DETECT)["private_ipv4"]
        for address in ("10.0.0.0", "10.255.255.255", "172.16.0.0",
                        "172.31.255.255", "192.168.0.0", "192.168.255.255"):
            self.assertTrue(private(address), address)
        for address in ("9.255.255.255", "11.0.0.0", "172.15.255.255",
                        "172.32.0.0", "192.168.1.1\n", None):
            self.assertFalse(private(address), address)

    def test_browse_failure(self):
        port = self.listen(self.lan)
        self.set_browse([record(self.lan, port)], mode="fail")
        self.run_detect("DIRECT")

    def test_browse_timeout(self):
        port = self.listen(self.lan)
        self.set_browse([record(self.lan, port)], mode="timeout")
        self.run_detect("DIRECT", limit=3.5)

    def test_missing_browse(self):
        if os.path.exists("/usr/bin/avahi-browse") or os.path.exists("/bin/avahi-browse"):
            self.skipTest("avahi-browse is installed system-wide")
        (self.bin / "avahi-browse").unlink()
        self.run_detect("DIRECT")

    def test_invalid_interface_output(self):
        self.script("ip", "print('not json')\n")
        self.run_detect("DIRECT")
        self.assertFalse(self.calls.exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
