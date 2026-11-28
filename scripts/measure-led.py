"""Measure loopback LED round trips, idle and during one simulated stuck read."""
import argparse
import csv
import json
import math
from pathlib import Path
import socket
import time


def run(port, count):
    observations = []
    with socket.create_connection(("127.0.0.1", port), timeout=10) as transport:
        with transport.makefile("rb") as reader:
            def send(ident, method, params):
                request = {"jsonrpc": "2.0", "id": ident, "method": method, "params": params}
                transport.sendall(json.dumps(request).encode() + b"\n")

            def receive(ident):
                message = json.loads(reader.readline(16386))
                if message.get("id") != ident:
                    raise RuntimeError(f"Expected {ident!r}, received {message}. "
                                       "Use timeout simulation and a longer sensor deadline.")
                return message

            send("backend", "system.status", {})
            if receive("backend").get("result", {}).get("backend") != "sim":
                raise RuntimeError("This experiment requires a simulated LED.")
            send("initial", "led.get", {})
            initial = receive("initial")["result"]["on"]
            try:
                for phase in ("idle", "sensor_pending"):
                    if phase == "sensor_pending":
                        send("stalled", "sensor.read", {})
                        send("busy", "sensor.read", {})
                        if receive("busy").get("error", {}).get("code") != -32001:
                            raise RuntimeError("Expected an occupied sensor slot")
                    for index in range(count):
                        ident = f"{phase}-{index}"
                        target = index % 2 == 0
                        start = time.perf_counter_ns()
                        send(ident, "led.set", {"on": target})
                        reply = receive(ident)
                        elapsed = (time.perf_counter_ns() - start) / 1_000_000
                        if reply.get("result", {}).get("on") is not target:
                            raise RuntimeError(f"Unexpected LED response: {reply}")
                        observations.append((phase, index + 1, elapsed))
                if receive("stalled").get("error", {}).get("code") != -32002:
                    raise RuntimeError("Start the service with --sim-mode timeout")
            finally:
                send("restore", "led.set", {"on": initial})
                # A failed experiment may leave an older response in front of the ACK.
                while True:
                    line = reader.readline(16386)
                    if not line:
                        raise ConnectionError("Service disconnected before LED restore")
                    ack = json.loads(line)
                    if ack.get("id") == "restore":
                        if ack.get("result", {}).get("on") is not initial:
                            raise RuntimeError(f"LED restore failed: {ack}")
                        break
    return observations


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--samples", type=int, choices=range(1, 1001), metavar="1..1000", default=100)
    parser.add_argument("--csv", type=Path)
    args = parser.parse_args()
    rows = run(args.port, args.samples)
    if args.csv:
        with args.csv.open("w", encoding="utf-8", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(["phase", "request", "round_trip_ms"])
            writer.writerows(rows)
    for phase in ("idle", "sensor_pending"):
        values = sorted(r[2] for r in rows if r[0] == phase)
        print(f"{phase}: n={len(values)}", end="")
        for p in (50, 95, 99):
            print(f", P{p}={values[math.ceil(len(values)*p/100)-1]:.3f} ms", end="")
        print()


if __name__ == "__main__":
    main()
