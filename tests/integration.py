"""Exercise the shipped C++ service over a real TCP connection (stdlib only)."""
import contextlib
import json
import os
from pathlib import Path
import queue
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest


SERVER, SENSOR = map(os.path.abspath, sys.argv[1:3])
del sys.argv[1:3]


@contextlib.contextmanager
def server(*args, env=None):
    with subprocess.Popen(
        [SERVER, "--port", "0", *args],
        stdout=subprocess.PIPE, stderr=None, env=env, text=True,
    ) as child:
        try:
            ready = queue.Queue()
            threading.Thread(target=lambda: ready.put(child.stdout.readline()), daemon=True).start()
            line = ready.get(timeout=8).strip().split()
            if len(line) != 3 or line[0] != "LISTENING":
                raise RuntimeError(f"Unexpected startup response: {line!r}")
            yield child, int(line[2])
        finally:
            if child.poll() is None:
                child.terminate()
            try:
                child.wait(4)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()
                raise


def frame(method, ident, **params):
    request = dict(jsonrpc="2.0", method=method, id=ident, params=params)
    return json.dumps(request).encode() + b"\n"


class Peer:
    def __init__(self, port):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.reader = self.sock.makefile("rb")

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.reader.close()
        self.sock.close()

    def receive(self):
        reply = json.loads(self.reader.readline(32768))
        if reply["jsonrpc"] != "2.0":
            raise AssertionError(reply)
        return reply

    def call(self, method, ident, **params):
        self.sock.sendall(frame(method, ident, **params))
        reply = self.receive()
        if reply["id"] != ident:
            raise AssertionError(reply)
        return reply


class Integration(unittest.TestCase):
    def test_split_and_coalesced_frames_shared_led(self):
        with server() as (_, port), Peer(port) as a, Peer(port) as b:
            request = frame("led.set", "fragmented", on=True)
            a.sock.sendall(request[:7])
            time.sleep(0.03)
            a.sock.sendall(request[7:] + frame("system.status", 2))
            replies = {r["id"]: r["result"] for r in [a.receive(), a.receive()]}
            self.assertIs(replies["fragmented"]["on"], True)
            self.assertEqual(replies[2]["backend"], "sim")
            self.assertIs(b.call("led.get", 0)["result"]["on"], True)
            sample = b.call("sensor.read", 1)["result"]
            self.assertIn("temperature_c", sample)
            self.assertTrue(0 <= sample["humidity_pct"] <= 100)

    def test_errors_do_not_break_next_frame(self):
        with server() as (_, port), Peer(port) as peer:
            peer.sock.sendall(b'{"unfinished":\n')
            response = peer.receive()
            self.assertIsNone(response["id"])
            self.assertEqual(response["error"]["code"], -32700)
            self.assertEqual(peer.call("absent", 0)["error"]["code"], -32601)
            self.assertEqual(peer.call("led.set", 1, on="true")["error"]["code"], -32602)
            self.assertIs(peer.call("led.get", 2)["result"]["on"], False)

    def test_sensor_deadline_allows_control_and_releases_slot(self):
        with server("--sim-mode", "timeout", "--timeout-ms", "1100") as (_, port), Peer(port) as peer:
            peer.sock.sendall(frame("sensor.read", "pending") +
                              frame("sensor.read", "busy") + frame("led.set", "led", on=True))
            replies = [peer.receive(), peer.receive(), peer.receive()]
            self.assertEqual(replies[-1]["id"], "pending")
            by_id = {r["id"]: r for r in replies}
            self.assertEqual(by_id["busy"]["error"]["code"], -32001)
            self.assertIs(by_id["led"]["result"]["on"], True)
            self.assertEqual(by_id["pending"]["error"]["code"], -32002)
            end = time.monotonic() + 3
            while time.monotonic() < end:
                reply = peer.call("sensor.read", "again")
                if reply["error"]["code"] != -32001:
                    break
                time.sleep(.03)
            self.assertEqual(reply["error"]["code"], -32002)

    def test_sensor_error_isolated(self):
        with server("--sim-mode", "error") as (_, port), Peer(port) as peer:
            self.assertEqual(peer.call("sensor.read", 1)["error"]["code"], -32003)
            self.assertIs(peer.call("led.set", 2, on=True)["result"]["on"], True)

    def test_notification_and_oversize_disconnect(self):
        with server() as (_, port), Peer(port) as peer:
            peer.sock.sendall(b'{"jsonrpc":"2.0","method":"led.set","params":{"on":true}}\n')
            self.assertIs(peer.call("led.get", 0)["result"]["on"], True)
            peer.sock.sendall(b"null\n")
            self.assertEqual(peer.receive()["error"]["code"], -32600)
            peer.sock.sendall(b"x" * 16385)
            self.assertEqual(peer.receive()["error"]["code"], -32600)
            self.assertEqual(peer.reader.read(1), b"")
            with Peer(port) as other:
                self.assertIs(other.call("led.get", 0)["result"]["on"], True)

    def test_disconnect_during_read(self):
        with server("--sim-mode", "timeout", "--timeout-ms", "300") as (_, port):
            with Peer(port) as a:
                a.sock.sendall(frame("sensor.read", 1) + frame("system.status", 2))
                self.assertEqual(a.receive()["id"], 2)
            with Peer(port) as b:
                self.assertIs(b.call("led.set", 1, on=True)["result"]["on"], True)
                time.sleep(.45)
                self.assertEqual(b.call("sensor.read", 2)["error"]["code"], -32002)

    def test_linux_adapter_with_fixture(self):
        with tempfile.TemporaryDirectory() as base:
            root = Path(base)
            led = root / "brightness"
            led.write_text("0\n")
            (root / "in_temp_input").write_text("24100\n")
            humidity = root / "in_humidityrelative_input"
            humidity.write_text("50300\n")
            with server("--backend", "linux", "--sensor-program", SENSOR, "--led-path", str(led),
                        env={**os.environ, "HOME_IIO_DIR": base}) as (_, port), Peer(port) as peer:
                self.assertEqual(peer.call("system.status", 1)["result"]["backend"], "linux")
                self.assertIs(peer.call("led.set", 2, on=True)["result"]["on"], True)
                self.assertEqual(int(led.read_text()), 1)
                result = peer.call("sensor.read", 3)["result"]
                self.assertAlmostEqual(result["temperature_c"], 24.1)
                self.assertAlmostEqual(result["humidity_pct"], 50.3)
                humidity.unlink()
                self.assertEqual(peer.call("sensor.read", 4)["error"]["code"], -32003)

    @unittest.skipUnless(os.name == "posix", "POSIX signal lifecycle")
    def test_terminate_during_read(self):
        with server("--sim-mode", "timeout", "--timeout-ms", "9000") as (child, port), Peer(port) as peer:
            peer.sock.sendall(frame("sensor.read", 1) + frame("system.status", 2))
            self.assertEqual(peer.receive()["id"], 2)
            child.send_signal(signal.SIGTERM)
            self.assertEqual(child.wait(timeout=3), 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
