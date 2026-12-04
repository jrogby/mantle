"""Start/stop a mantle instance for the integration tests."""

import os
import subprocess
import time

import requests

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MANTLE_PATH = os.path.join(ROOT, "build", "mantle")
LOG_DIR = os.path.join(ROOT, "build", "test-logs")
PORT = 7500
BASE_URL = f"http://127.0.0.1:{PORT}"


class MANTLEProcess:
    def __init__(self, name: str, args=None):
        self.name = name
        self.args = args or []
        self.proc = None
        self.log = None

    def start(self) -> bool:
        if not os.path.exists(MANTLE_PATH):
            print(f"✗ mantle binary not found at {MANTLE_PATH}, build first: ./build.sh")
            return False
        os.makedirs(LOG_DIR, exist_ok=True)
        log_path = os.path.join(LOG_DIR, f"{self.name}.log")
        # log to a file: an unread PIPE fills up and blocks mantle
        self.log = open(log_path, "w")
        self.proc = subprocess.Popen([MANTLE_PATH, "-P", str(PORT)] + self.args,
                                     stdout=self.log, stderr=subprocess.STDOUT, cwd=ROOT)
        for _ in range(40):
            if self.proc.poll() is not None:
                break
            try:
                if requests.get(f"{BASE_URL}/factory/list", timeout=1).status_code == 200:
                    print(f"✓ mantle started (PID {self.proc.pid}, log {log_path})")
                    return True
            except requests.RequestException:
                pass
            time.sleep(0.25)
        print(f"✗ mantle did not start, see {log_path}")
        self.stop()
        return False

    def stop(self):
        if self.proc is None:
            return
        self.proc.terminate()
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        self.proc = None
        if self.log:
            self.log.close()
            self.log = None
