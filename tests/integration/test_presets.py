"""Every shipped preset and test fixture runs headless: frames reach every module, no errors."""

import re

import pytest
from mantle import LOG_DIR, MODEL_TIMEOUT, ROOT, Mantle, headless

PRESETS = sorted((ROOT / "presets").glob("*.txt"))
FIXTURES = ROOT / "tests" / "fixtures"
CATEGORIES = {"basic", "tracking", "face", "fx", "swap", "bench", "record"}
# these work in notifyData() and do not count frames (TUIO: see test_tracking.py)
UNCOUNTED = {"Dump", "Tuio", "Tuio2"}


def missing_files(modules: dict) -> list[str]:
    """Media and models the running pipeline refers to that are not on this machine."""
    missing = set()
    for m in modules.values():
        for name, value in m["properties"].items():
            if re.match(r"(media|data/models)/\S+\.\w+$", value) and not (ROOT / value).exists():
                missing.add(value)
    return sorted(missing)


def missing_in_error(error: str) -> str | None:
    """The absent file a module complains about (models it picks itself, e.g. by preset)."""
    for path in re.findall(r"(?:media|data/models)/[\w./-]+\.\w+", error):
        if not (ROOT / path).exists():
            return path
    return None


def run_headless(name: str, source, tmp_path):
    pipeline = tmp_path / "pipeline.txt"
    pipeline.write_text(headless(source.read_text(), tmp_path))
    for path in re.findall(r"media/\S+", pipeline.read_text()):
        if not (ROOT / path).exists():
            pytest.skip(f"{path} is not here")
    with Mantle(name, pipeline) as m:
        if missing := missing_files(m.modules()):
            pytest.skip(f"{', '.join(missing)} not here (scripts/download-models.sh)")
        kinds = {mid: mod["name"] for mid, mod in m.modules().items()}
        # a still image is one frame
        need = 3 if "Video" in kinds.values() else 1
        waiting = set()

        def check_errors(stats):
            for mid, s in stats.items():
                if error := s.get("error"):
                    if path := missing_in_error(error):
                        pytest.skip(f"{path} is not here")
                    raise AssertionError(f"{mid}: {error}, see {m.log_path}")

        def done():
            stats = m.stats()
            check_errors(stats)
            waiting.clear()
            waiting.update(mid for mid, s in stats.items() if kinds[mid] not in UNCOUNTED and s["total_process_frame"] < need)
            return not waiting

        m.wait(done, MODEL_TIMEOUT, lambda: f"no frames reach {sorted(waiting)}")
        writers = [mid for mid, kind in kinds.items() if kind == "VideoWriter"]
        m.ok("/pipeline/stop")
        check_errors(m.stats())  # models loaded by a worker thread: finished or failed by now
    for mid in writers:
        files = list(tmp_path.glob(f"{mid}*"))
        assert files and files[0].stat().st_size > 0, f"{mid} recorded nothing"


@pytest.mark.parametrize("preset", PRESETS, ids=lambda p: p.stem)
def test_preset_runs(preset, tmp_path):
    run_headless(preset.stem, preset, tmp_path)


@pytest.mark.parametrize("preset", PRESETS, ids=lambda p: p.stem)
def test_preset_header(preset):
    assert preset.stem.split("-")[0] in CATEGORIES
    head = preset.read_text().splitlines()[:3]
    for line, key in zip(head, ("title", "category", "description"), strict=True):
        assert re.match(rf"# {key}: \S", line), f"line '{line}' is not the {key}"


def test_missing_video_is_reported():
    with Mantle("fixture-missing-video", FIXTURES / "invalid-video-filename.txt") as m:
        error = m.wait(lambda: m.stats()["video"].get("error"), 10, "no error reported")
        assert "Unable to open video file" in error


def test_bad_connection_is_refused():
    # an image into a blob input: mantle refuses to load the file and exits
    with pytest.raises(AssertionError, match="exited with 1"):
        with Mantle("fixture-bad-connection", FIXTURES / "invalid-channel-blobtracker.txt"):
            pass
    assert "accepts <" in (LOG_DIR / "fixture-bad-connection.log").read_text()


def test_pipeline_with_old_module_names(tmp_path):
    """Frames pass through every module, also where a grayscale result was on output 1."""
    run_headless("fixture-old-names", FIXTURES / "old-names.txt", tmp_path)
