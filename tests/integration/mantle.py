"""Start, drive and stop a headless mantle process for the tests."""

import re
import socket
import subprocess
import time
from pathlib import Path

import requests

ROOT = Path(__file__).resolve().parents[2]
BINARY = ROOT / "build" / "mantle"
LOG_DIR = ROOT / "build" / "test-logs"

# loading a model the first time compiles it for CoreML, which can take minutes
# (stopping waits for a module that is loading its model)
MODEL_TIMEOUT = 240


def free_port() -> int:
    # never 7500: a mantle the developer is running there would answer the tests
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Mantle:
    """A mantle process; use as a context manager. Fails if it exits badly."""

    def __init__(self, name: str, pipeline: Path | None = None):
        self.name = re.sub(r"\W+", "-", name)
        self.pipeline = pipeline
        self.log_path = LOG_DIR / f"{self.name}.log"

    def __enter__(self):
        LOG_DIR.mkdir(parents=True, exist_ok=True)
        self.url = f"http://127.0.0.1:{(port := free_port())}"
        cmd = [str(BINARY), "-P", str(port)]
        if self.pipeline:
            cmd += ["-l", str(self.pipeline)]
        self.log = open(self.log_path, "w")  # a file: an unread pipe fills up and blocks mantle
        self.proc = subprocess.Popen(cmd, stdout=self.log, stderr=subprocess.STDOUT, cwd=ROOT)
        try:
            self.wait(lambda: self._answers(), 30, "mantle did not start")
        except BaseException:
            self.kill()
            raise
        return self

    def __exit__(self, exc_type, *_):
        if exc_type:
            self.kill()
            return
        self.proc.terminate()
        try:
            code = self.proc.wait(timeout=MODEL_TIMEOUT)
        except subprocess.TimeoutExpired:
            self.kill()
            raise AssertionError(f"mantle did not stop, see {self.log_path}")
        self.log.close()
        assert code == 0, f"mantle exited with {code}, see {self.log_path}"

    def kill(self):
        self.proc.kill()
        self.proc.wait()
        self.log.close()

    def _answers(self) -> bool:
        try:
            return self.get("/pipeline/status")["success"] == 1
        except requests.ConnectionError:
            return False

    def wait(self, condition, timeout: float, message):
        """Poll until condition() is true; fails at once when mantle dies."""
        end = time.monotonic() + timeout
        while True:
            code = self.proc.poll()
            assert code is None, f"mantle exited with {code}, see {self.log_path}"
            if result := condition():
                return result
            if time.monotonic() > end:
                text = message() if callable(message) else message
                raise AssertionError(f"{text} (after {timeout:.0f} s), see {self.log_path}")
            time.sleep(0.1)

    def get(self, path: str, **params) -> dict:
        return requests.get(self.url + path, params=params, timeout=MODEL_TIMEOUT).json()

    def ok(self, path: str, **params) -> dict:
        res = self.get(path, **params)
        assert res["success"] == 1, f"{path} {params}: {res.get('message')}"
        return res

    def modules(self) -> dict:
        return self.ok("/pipeline/status")["status"]["modules"]

    def stats(self) -> dict:
        return self.ok("/pipeline/stats")["stats"]

    def create(self, module: str) -> str:
        return self.ok("/pipeline/create", objectname=module)["message"]

    def set(self, module: str, name: str, value) -> None:
        self.ok("/pipeline/set", objectname=module, name=name, value=value)

    def value(self, module: str, name: str) -> str:
        return self.modules()[module]["properties"][name]


# ---------------------------------------------------------------- headless pipelines

CAMERA_CLIP = "media/target-1080p.mp4"  # stands in for the camera


def headless(text: str, out_dir: Path, tuio_port: int = 9) -> str:
    """The pipeline without windows, camera or files outside out_dir.

    ImageDisplay modules go, Camera becomes a looping Video, recordings are
    written to out_dir and TUIO goes to tuio_port (default: the discard port,
    not to a client that may be running here).
    """
    lines = [line for line in text.splitlines() if line.strip() and not line.startswith("#")]
    # older files have "pipeline" before each command
    tokens = [line.removeprefix("pipeline ").split() for line in lines]
    created = {t[2]: t[1] for t in tokens if t[0] == "create"}
    displays = {mid for mid, kind in created.items() if kind == "ImageDisplay"}
    result = []
    for line, t in zip(lines, tokens):
        if t[0] == "create":
            if t[2] in displays:
                continue
            if t[1] == "Camera":
                result += [f"create Video {t[2]}", f"set {t[2]} filename {CAMERA_CLIP}",
                           f"set {t[2]} loop true"]
                continue
        elif t[0] == "connect" and t[3] in displays:
            continue
        elif t[0] == "set":
            if t[1] in displays or (created.get(t[1]) == "Camera" and t[2] == "index"):
                continue
            if created.get(t[1]) == "VideoWriter" and t[2] in ("filename", "record"):
                continue
        result.append(line)
    for mid, kind in created.items():
        if kind == "VideoWriter":
            result.append(f"set {mid} filename {out_dir / mid}.mp4")
            result.append(f"set {mid} record true")
        if kind in ("Tuio", "Tuio2"):
            result.append(f"set {mid} port {tuio_port}")
    return "\n".join(result) + "\n"

