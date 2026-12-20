#!/usr/bin/env python3
"""Screenshots of the web GUI for README.md: uv run --group docs scripts/screenshots.py

Each shot starts mantle headless with a preset (camera -> media/target-1080p.mp4,
no windows), opens the GUI in headless Chromium, lets frames run, selects a module
and saves a PNG in docs/images/. Needs a built ./build/mantle and the models the
presets use (scripts/download-models.sh).

  scripts/screenshots.py              all shots
  scripts/screenshots.py face-mesh    only the shots named (out-*: one module's output)
  scripts/screenshots.py --list       show the shots
"""

import argparse
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests" / "integration"))
from mantle import MODEL_TIMEOUT, Mantle, headless

OUT = ROOT / "docs" / "images"
VIEWPORT = {"width": 1600, "height": 900}

# name: (preset, module to select, tab: properties / preview / None, extra GUI step)
SHOTS = {
    "pipeline": ("fx-face-paint", "fx", "preview", None),
    "face-mesh": ("face-mesh", "mesh", "preview", None),
    "properties": ("face-edit", "age", "properties", None),
    "presets": ("basic-blur", "blur", "preview", "presets"),
}

# module outputs at full size, for the module examples in README.md
# name: (preset, module, output index or None for the default, crop (x0, y0, x1, y1) in 0..1 or None)
FACE = (0.12, 0.0, 0.52, 0.72)  # the face in media/target-1080p.mp4
EYES = (0.16, 0.18, 0.40, 0.40)
OUTPUTS = {
    "out-face-detector": ("face-detector", "faces", 0, FACE),
    "out-face-mesh": ("face-mesh", "mesh", 0, FACE),
    "out-head-pose": ("tracking-head-pose-camera", "pose", 0, FACE),
    "out-eyes": ("tracking-eyes2", "eyes", 0, EYES),
    "out-face-paint": ("fx-face-paint", "fx", 0, FACE),
    "out-face-warp": ("fx-face-warp", "fx", 0, FACE),
    "out-laser-eyes": ("fx-laser-eyes", "fx", 0, None),
    "out-thermal-scan": ("fx-thermal-scan", "fx", 0, None),
    "out-ascii-mirror": ("fx-ascii-mirror", "fx", 0, None),
}


def wait_frames(m: Mantle, frames: int = 10) -> None:
    def done():
        stats = m.stats()
        for mid, s in stats.items():
            if s.get("error"):
                raise RuntimeError(f"{mid}: {s['error']}, see {m.log_path}")
        kinds = {mid: mod["name"] for mid, mod in m.modules().items()}
        # TUIO and Dump count no frames; a still image is one frame
        counted = [
            s["total_process_frame"]
            for mid, s in stats.items()
            if kinds[mid] not in ("Dump", "Tuio", "Tuio2")
        ]
        need = 1 if "Image" in kinds.values() else frames
        return all(n >= need for n in counted)

    m.wait(done, MODEL_TIMEOUT, "no frames")


def shoot(
    page, name: str, preset: str, module: str, tab: str | None, extra: str | None
) -> Path:
    with tempfile.TemporaryDirectory() as tmp:
        pipeline = Path(tmp) / "pipeline.txt"
        pipeline.write_text(
            headless((ROOT / "presets" / f"{preset}.txt").read_text(), Path(tmp))
        )
        with Mantle(f"screenshot-{name}", pipeline) as m:
            wait_frames(m)
            page.goto(m.url + "/")
            page.wait_for_function(
                "window.mantleApp && window.mantleApp.canvas.nodes.length > 0"
            )
            page.click("#btn-autolayout")
            page.evaluate("id => window.mantleApp.selectModule(id)", module)
            if tab:
                page.evaluate("t => window.mantleApp.ui.switchTab(t)", tab)
            if tab == "preview":
                page.wait_for_function(
                    "document.getElementById('preview-image').naturalWidth > 0"
                )
            if extra == "presets":
                page.click("#btn-presets")
                page.wait_for_selector("#modal", state="visible")
            time.sleep(1.5)  # fps counter and stream settle
            page.evaluate("document.getElementById('status-message').textContent = ''")
            path = OUT / f"{name}.png"
            page.screenshot(path=str(path))
            m.ok("/pipeline/stop")
    return path


def shoot_output(
    page, name: str, preset: str, module: str, index: int | None, crop
) -> Path:
    with tempfile.TemporaryDirectory() as tmp:
        pipeline = Path(tmp) / "pipeline.txt"
        pipeline.write_text(
            headless((ROOT / "presets" / f"{preset}.txt").read_text(), Path(tmp))
        )
        with Mantle(f"screenshot-{name}", pipeline) as m:
            wait_frames(m, 30)
            url = f"{m.url}/pipeline/stream?objectname={module}&max={1920 if crop else 1280}&delay=40"
            if index is not None:
                url += f"&index={index}"
            page.set_content(
                f'<body style="margin:0;background:#000"><img id="i" src="{url}"></body>'
            )
            page.wait_for_function("document.getElementById('i').naturalWidth > 0")
            time.sleep(1)
            box = page.locator("#i").bounding_box()
            x0, y0, x1, y1 = crop or (0, 0, 1, 1)
            clip = {
                "x": box["x"] + x0 * box["width"],
                "y": box["y"] + y0 * box["height"],
                "width": (x1 - x0) * box["width"],
                "height": (y1 - y0) * box["height"],
            }
            path = OUT / f"{name}.jpg"  # photos: JPEG keeps the repository small
            page.screenshot(path=str(path), clip=clip, type="jpeg", quality=82)
            page.set_content("")  # closes the stream before mantle stops
            m.ok("/pipeline/stop")
    return path


def main() -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("shots", nargs="*", help="shot names (default: all)")
    ap.add_argument("--list", action="store_true", help="list the shots")
    args = ap.parse_args()
    if args.list:
        for name, (preset, module, *_rest) in (SHOTS | OUTPUTS).items():
            print(f"{name:20} {preset} ({module})")
        return 0
    if unknown := set(args.shots) - SHOTS.keys() - OUTPUTS.keys():
        ap.error(f"unknown shots: {', '.join(sorted(unknown))}")
    if not (ROOT / "build" / "mantle").exists():
        ap.error("build/mantle is missing: ./run.sh build")

    from playwright.sync_api import sync_playwright

    OUT.mkdir(parents=True, exist_ok=True)
    failed = 0
    with sync_playwright() as pw:
        try:
            browser = pw.chromium.launch()
        except Exception:  # noqa: BLE001 - Playwright's own Chromium not downloaded: use Google Chrome
            browser = pw.chromium.launch(channel="chrome")
        page = browser.new_page(
            viewport={"width": 1920, "height": 1080}, device_scale_factor=1
        )
        for name in args.shots or [*SHOTS, *OUTPUTS]:
            try:
                if name in SHOTS:
                    page.set_viewport_size(VIEWPORT)
                    path = shoot(page, name, *SHOTS[name])
                else:
                    page.set_viewport_size({"width": 1920, "height": 1080})
                    path = shoot_output(page, name, *OUTPUTS[name])
                print(f"✓ {path.relative_to(ROOT)}")
            except Exception as e:  # noqa: BLE001 - keep going: one missing model should not stop the rest
                failed += 1
                print(f"✗ {name}: {e}")
        browser.close()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
