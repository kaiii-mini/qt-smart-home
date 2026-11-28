"""Launch a matching local server + panel. Closing the panel stops the demo."""
import argparse
import os
from pathlib import Path
import queue
import signal
import subprocess
import sys
import threading


def main():
    root = Path(__file__).resolve().parent.parent
    default_build = "build-win" if os.name == "nt" else "build-linux"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=root / default_build / "bin")
    parser.add_argument("--mode", choices=["normal", "timeout", "error"], default="normal")
    args = parser.parse_args()
    suffix = ".exe" if os.name == "nt" else ""
    server = args.bin.resolve() / ("home_server" + suffix)
    panel = args.bin.resolve() / ("home_panel" + suffix)
    if not server.is_file() or not panel.is_file():
        parser.error(f"Build home_server and home_panel first, or pass --bin. Checked {args.bin}")
    process_flags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0
    with subprocess.Popen([str(server), "--sim-mode", args.mode, "--port", "0"],
                          stdout=subprocess.PIPE, text=True, creationflags=process_flags) as device:
        try:
            startup = queue.Queue()
            threading.Thread(target=lambda: startup.put(device.stdout.readline()), daemon=True).start()
            try:
                ready = startup.get(timeout=8).split()
            except queue.Empty:
                ready = []
            if len(ready) != 3 or ready[0] != "LISTENING":
                raise RuntimeError(f"Device service failed to start ({device.poll()})")
            return subprocess.call([str(panel), "--host", ready[1], "--port", ready[2], "--connect"])
        finally:
            if device.poll() is None:
                try:
                    if os.name == "nt":
                        device.send_signal(signal.CTRL_BREAK_EVENT)
                    else:
                        device.terminate()
                except OSError:
                    device.terminate()
            try:
                device.wait(timeout=4)
            except subprocess.TimeoutExpired:
                device.kill()
                device.wait()


if __name__ == "__main__":
    sys.exit(main())
