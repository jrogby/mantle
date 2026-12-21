#!/usr/bin/env python3
"""Throughput of typical pipelines: uv run scripts/benchmark.py [case ...]

Each case runs headless (no windows, camera -> media/target-1080p.mp4) with every
Video set to realtime 0 and loop 1, so sources run as fast as the pipeline takes
frames. After a warm-up (models load, CoreML compiles) frames are counted for a
fixed time. Prints a Markdown table: pipeline fps (frames through the slowest
module) and the slowest module's ms per frame. Cases whose media or models are
missing are skipped.

  scripts/benchmark.py                 all cases
  scripts/benchmark.py --list          show the cases
  scripts/benchmark.py --seconds 20    measure longer (default 10)
  scripts/benchmark.py --threads all   every module on its own thread (none: none,
                                       default: as the pipeline says)
"""

import argparse
import platform
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests" / "integration"))
from mantle import MODEL_TIMEOUT, Mantle, headless

UNCOUNTED = {"Dump", "Tuio", "Tuio2"}
K8 = "media/test-8k.mp4"

# name: (description, preset name or inline pipeline)
CASES = {
    "decode-8k-hw": (
        "8K HEVC decode, VideoToolbox (frames stay on the GPU)",
        f"""
create Video v
set v filename {K8}
set v decoder videotoolbox
connect v 1 none 0
""",
    ),
    "decode-8k-sw": (
        "8K HEVC decode, OpenCV/FFmpeg (CPU)",
        f"""
create Video v
set v filename {K8}
set v decoder opencv
""",
    ),
    "transcode-8k-4k": (
        "8K → 4K HEVC transcode on the GPU (record-gpu)",
        f"""
create Video v
set v filename {K8}
set v decoder videotoolbox
create GpuTransform xf
set xf width 3840
create VideoWriter rec
set rec codec hevc
set rec bitrate 40000
connect v 1 xf 0
connect xf 0 rec 0
""",
    ),
    "transcode-8k-8k": (
        "8K → 8K HEVC re-encode on the GPU",
        f"""
create Video v
set v filename {K8}
set v decoder videotoolbox
create VideoWriter rec
set rec codec hevc
set rec bitrate 100000
connect v 1 rec 0
""",
    ),
    "tone-map-hdr": (
        "HDR10 1080p → SDR tone map (basic-hdr-tone-map)",
        "basic-hdr-tone-map",
    ),
    "blur": ("1080p gaussian blur (basic-blur)", "basic-blur"),
    "face-mesh": ("1080p face detect + 478-point mesh (face-mesh)", "face-mesh"),
    "face-paint": ("1080p face paint (fx-face-paint)", "fx-face-paint"),
    "swap-1080p": (
        "1080p face swap, inswapper fp16 (bench-swap-basic)",
        "bench-swap-basic",
    ),
    "swap-8k-proxy": (
        "8K face swap on a 4K proxy, HEVC recording (bench-swap-8k-proxy)",
        "bench-swap-8k-proxy",
    ),
    "swap-vr": ("VR180 face swap, unwarp/rewarp on the GPU (swap-vr)", "swap-vr"),
    "super-resolution": (
        "Super resolution (basic-super-resolution)",
        "basic-super-resolution",
    ),
}


def pipeline_text(source: str, out_dir: Path, threads: str = "default") -> str:
    text = (
        (ROOT / "presets" / f"{source}.txt").read_text()
        if "\n" not in source
        else source
    )
    text = "\n".join(line for line in text.splitlines() if "none 0" not in line)
    text = headless(text, out_dir)
    videos = re.findall(r"^create Video (\S+)", text, re.MULTILINE)
    text += "".join(f"set {v} realtime 0\nset {v} loop 1\n" for v in videos)
    if threads != "default":
        on = "true" if threads == "all" else "false"
        mods = re.findall(r"^create \S+ (\S+)", text, re.MULTILINE)
        text += "".join(f"set {mid} use_thread {on}\n" for mid in mods)
    return text


def run(
    name: str, source: str, seconds: float, warmup: float, threads: str = "default"
) -> tuple[float, str, float]:
    with tempfile.TemporaryDirectory() as tmp:
        pipeline = Path(tmp) / "pipeline.txt"
        pipeline.write_text(pipeline_text(source, Path(tmp), threads))
        for path in re.findall(r"(?:media|data/models)/\S+\.\w+", pipeline.read_text()):
            if not (ROOT / path).exists():
                raise FileNotFoundError(path)
        with Mantle(f"bench-{name}", pipeline) as m:
            kinds = {mid: mod["name"] for mid, mod in m.modules().items()}
            counted = [mid for mid, k in kinds.items() if k not in UNCOUNTED]

            def frames():
                stats = m.stats()
                for mid, s in stats.items():
                    if s.get("error"):
                        raise RuntimeError(f"{mid}: {s['error']}")
                return stats, min(stats[mid]["total_process_frame"] for mid in counted)

            m.wait(
                lambda: frames()[1] >= 3, MODEL_TIMEOUT, "no frames"
            )  # models loaded
            time.sleep(warmup)
            _, start = frames()
            t0 = time.monotonic()
            time.sleep(seconds)
            stats, end = frames()
            fps = (end - start) / (time.monotonic() - t0)
            slow = max(counted, key=lambda mid: stats[mid]["average_process_time"])
            m.ok("/pipeline/stop")
            return (
                fps,
                f"{kinds[slow]} ({slow})",
                stats[slow]["average_process_time"] * 1000,
            )


def machine() -> str:
    try:
        chip = subprocess.run(
            ["sysctl", "-n", "machdep.cpu.brand_string"],
            capture_output=True,
            text=True,
            check=False,
        ).stdout.strip()
        mem = (
            int(
                subprocess.run(
                    ["sysctl", "-n", "hw.memsize"],
                    capture_output=True,
                    text=True,
                    check=False,
                ).stdout
            )
            // 2**30
        )
        return f"{chip}, {mem} GB, macOS {platform.mac_ver()[0]}"
    except (OSError, ValueError):
        return platform.platform()


def main() -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("cases", nargs="*", help="case names (default: all)")
    ap.add_argument("--list", action="store_true", help="list the cases")
    ap.add_argument("--seconds", type=float, default=10, help="measuring time per case")
    ap.add_argument(
        "--warmup", type=float, default=3, help="seconds to run before measuring"
    )
    ap.add_argument(
        "--threads",
        choices=["default", "none", "all"],
        default="default",
        help="modules on their own thread: as the pipeline says, none, or all",
    )
    args = ap.parse_args()
    if args.list:
        for name, (desc, _) in CASES.items():
            print(f"{name:18} {desc}")
        return 0
    if unknown := set(args.cases) - CASES.keys():
        ap.error(f"unknown cases: {', '.join(sorted(unknown))}")

    print(
        f"Measured on {machine()}, {args.seconds:.0f} s per case, sources not paced"
        + ("" if args.threads == "default" else f", threads: {args.threads}")
        + ".\n"
    )
    print("| Use case | Pipeline fps | Slowest module | ms/frame |")
    print("|---|---:|---|---:|")
    for name in args.cases or CASES:
        desc, source = CASES[name]
        try:
            fps, slow, ms = run(name, source, args.seconds, args.warmup, args.threads)
            print(f"| {desc} | {fps:.0f} | {slow} | {ms:.1f} |", flush=True)
        except FileNotFoundError as e:
            print(f"<!-- {name}: skipped, {e} is not here -->", flush=True)
        except Exception as e:  # noqa: BLE001 - report and go on
            print(f"<!-- {name}: failed, {e} -->", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
