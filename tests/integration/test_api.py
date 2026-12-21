"""The HTTP API: build, connect and run a pipeline, settings, transport."""

import json
import shutil
import subprocess
import threading
import time
import urllib.request

import pytest
from mantle import ROOT, Mantle


@pytest.fixture(scope="module")
def daemon():
    with Mantle("api") as m:
        yield m


@pytest.fixture
def api(daemon):
    """The running mantle with an empty pipeline."""
    daemon.ok("/pipeline/stop")
    for mid in daemon.modules():
        daemon.ok("/pipeline/remove", objectname=mid)
    return daemon


def test_every_module_can_be_created(api):
    names = api.get("/factory/list")["list"]
    assert {"Video", "ColorSpace", "FaceDetector", "ToneMap"} <= set(names)
    for name in names:
        mid = api.create(name)
        assert api.modules()[mid]["name"] == name
        api.ok("/pipeline/remove", objectname=mid)
    assert api.modules() == {}


def test_every_module_is_classified(api):
    """Each module has a task category, an engine and only preset tags (for UI lists and filters)."""
    from test_presets import TAGS

    details = api.get("/factory/list")["details"]
    for name, m in details.items():
        assert m["category"] in {"source", "filter", "detection", "tracking", "face-fx", "output", "utility"}, name
        assert m["engine"] in {"cpu", "gpu", "onnx"}, name
        assert set(m["tags"]) <= TAGS and len(set(m["tags"])) == len(m["tags"]), name
    assert details["Video"]["category"] == "source" and details["FaceSwap"]["engine"] == "onnx"


def test_build_run_stop(api):
    vid, gray = api.create("Video"), api.create("ColorSpace")
    api.set(vid, "filename", "media/target-1080p.mp4")
    api.ok("/pipeline/connect", out=vid, outidx=0, **{"in": gray}, inidx=0)
    assert api.modules()[vid]["outputs"][0]["links"] == [{"module": gray, "input": 0}]
    for _ in range(3):  # restarting works and starts counting again
        api.ok("/pipeline/start")
        api.wait(lambda: api.stats()[gray]["total_process_frame"] > 2, 20, "no frames")
        api.ok("/pipeline/stop")
        assert api.get("/pipeline/status")["status"]["running"] == 0


def test_add_while_running(api):
    """Modules added to a running pipeline start on their first input (threaded or not)."""
    vid, gray = api.create("Video"), api.create("ColorSpace")
    api.set(vid, "filename", "media/target-1080p.mp4")
    api.set(vid, "use_thread", "true")  # pushes from its own thread
    api.ok("/pipeline/connect", out=vid, outidx=0, **{"in": gray}, inidx=0)
    api.ok("/pipeline/start")
    api.wait(lambda: api.stats()[gray]["total_process_frame"] > 2, 20, "no frames")
    added = []
    for threaded in ("false", "true"):
        mid = api.create("Blur")
        api.set(mid, "use_thread", threaded)
        api.ok("/pipeline/connect", out=vid, outidx=0, **{"in": mid}, inidx=0)
        added.append(mid)
    api.wait(lambda: min(api.stats()[m]["total_process_frame"] for m in added) > 2, 20, "added modules got no frames")
    assert all(api.modules()[m]["running"] for m in added)
    api.ok("/pipeline/stop")


def test_worker_threads(api):
    """Modules in their own threads get frames, and stop at any moment."""
    vid, gray, smooth = api.create("Video"), api.create("ColorSpace"), api.create("Blur")
    api.set(vid, "filename", "media/target-1080p.mp4")
    for mid in (vid, gray, smooth):
        api.set(mid, "use_thread", "true")
    api.ok("/pipeline/connect", out=vid, outidx=0, **{"in": gray}, inidx=0)
    api.ok("/pipeline/connect", out=vid, outidx=0, **{"in": smooth}, inidx=0)
    for i in range(20):
        api.ok("/pipeline/start")
        if i % 5 == 0:
            api.wait(lambda: min(api.stats()[m]["total_process_frame"] for m in (gray, smooth)) > 2, 20, "no frames")
        api.ok("/pipeline/stop")


def test_errors(api):
    assert api.get("/pipeline/create", objectname="NoSuchModule")["success"] == 0
    assert api.get("/pipeline/set", objectname="nobody", name="a", value="b")["success"] == 0
    assert api.get("/pipeline/preset/load", name="../README")["success"] == 0


def test_refused_connections(api):
    vid, gray, tracker = api.create("Video"), api.create("ColorSpace"), api.create("BlobTrackerGreedy")

    def connect(out, outidx, into, inidx):
        return api.get("/pipeline/connect", out=out, outidx=outidx, inidx=inidx, **{"in": into})

    assert connect(vid, 0, gray, 0)["success"] == 1
    assert "accepts blob" in connect(vid, 0, tracker, 0)["message"]
    for outidx, inidx in ((9, 0), (-1, 0), (0, 9), (0, -1)):
        assert connect(vid, outidx, gray, inidx)["success"] == 0
    assert api.modules()[vid]["outputs"][0]["links"] == [{"module": gray, "input": 0}]  # the good one stays
    assert connect("NULL", 0, gray, 0)["success"] == 1
    assert api.modules()[vid]["outputs"][0]["links"] == []


def test_set_and_reset(api):
    tm = api.create("ToneMap")
    api.set(tm, "preset", "punchy")
    assert api.value(tm, "operator") == "agx"
    api.set(tm, "contrast", 1.2)
    assert api.value(tm, "preset") == "custom"
    api.ok("/pipeline/reset", objectname=tm, name="contrast")
    assert float(api.value(tm, "contrast")) == 1.0
    api.ok("/pipeline/reset", objectname=tm)
    assert api.value(tm, "preset") == "natural"
    assert api.value(tm, "operator") == "bt2390"


def test_show_if_in_the_gui(api):
    """The GUI's own rule evaluation on what the API reports."""
    if not (node := shutil.which("node")):
        pytest.skip("node is not here")
    tm = api.create("ToneMap")
    script = f"""
        const {{ PropertyEditor }} = await import({json.dumps((ROOT / "gui/html/js/properties.js").as_uri())});
        const [infos, values] = JSON.parse(await new Response(process.stdin).text());
        const shown = Object.keys(infos).filter(k => PropertyEditor.showIf(infos[k].show_if, values));
        console.log(JSON.stringify(shown));
    """

    def shown():
        mod = api.modules()[tm]
        out = subprocess.run([node, "--input-type=module", "-e", script], text=True, check=True, capture_output=True,
                             input=json.dumps([mod["propertiesInfos"], mod["properties"]]))
        return set(json.loads(out.stdout))

    assert "mode" in shown() and not {"knee", "compensation"} & shown()  # bt2390, metering off
    api.set(tm, "operator", "mobius")
    api.set(tm, "metering", "center")
    assert {"mode", "knee", "compensation"} <= shown()
    api.set(tm, "operator", "agx")
    assert not {"mode", "knee"} & shown()


def test_transport(api):
    """Seek, step and in/out points of a video are frame exact."""
    vid, img = api.create("Video"), api.create("Image")
    api.set(vid, "filename", "media/target-1080p.mp4")
    api.set(img, "filename", "media/fidtest1.jpg")
    api.ok("/pipeline/start")
    api.ok("/pipeline/pause", state="on")

    def video():
        return next(v for v in api.get("/pipeline/transport")["videos"] if v["id"] == vid)

    def at(frame):
        api.wait(lambda: video()["frame"] == frame, 5, lambda: f"at frame {video()['frame']}, not {frame}")

    try:
        api.wait(lambda: video()["open"] and video()["frames"] > 100, 10, "video did not open")
        api.ok("/pipeline/transport", objectname=vid, cmd="seek", frame=50)
        at(50)
        api.ok("/pipeline/transport", objectname=vid, cmd="step", delta=1)
        at(51)
        api.ok("/pipeline/transport", objectname=vid, cmd="step", delta=-3)
        at(48)
        api.ok("/pipeline/transport", objectname=vid, cmd="in")
        api.ok("/pipeline/transport", objectname=vid, cmd="out", frame=60)
        assert (video()["in"], video()["out"]) == (48, 60)
        assert api.get("/pipeline/transport", objectname=img, cmd="seek", frame=5)["success"] == 0
    finally:
        api.ok("/pipeline/pause", state="off")


def test_gui_of_a_module_without_one(api):
    """Used to stop the whole program."""
    mid = api.create("Video")
    assert "no gui" in api.get("/pipeline/gui", objectname=mid)["message"]
    assert api.get("/pipeline/status")["success"] == 1


def read_jpeg(stream):
    """The next image of an open preview stream."""
    assert stream.readline().strip() == b"--mjpegstream"
    headers = {}
    while line := stream.readline().strip():
        key, value = line.decode().split(": ")
        headers[key] = value
    data = stream.read(int(headers["Content-Length"]))
    assert data[:2] == b"\xff\xd8" and data[-2:] == b"\xff\xd9"
    return data


def test_preview_stream(api):
    """Previews, also of a video without GPU frames; they end when the module is removed."""
    src, gray = api.create("Video"), api.create("ColorSpace")
    api.set(src, "filename", "media/target-1080p.mp4")
    api.set(src, "decoder", "opencv")  # no GPU frames: the Frame output stays empty
    api.set(src, "loop", "true")
    api.ok("/pipeline/connect", out=src, outidx=0, **{"in": gray}, inidx=0)
    api.ok("/pipeline/start")
    for mid, params in ((src, "&max=64"), (src, "&index=0"), (gray, "&scale=2")):
        url = f"{api.url}/pipeline/stream?objectname={mid}&delay=20{params}"
        with urllib.request.urlopen(url, timeout=10) as stream:
            assert stream.headers["Content-Type"].startswith("multipart/x-mixed-replace")
            read_jpeg(stream)
            read_jpeg(stream)
    with urllib.request.urlopen(f"{api.url}/pipeline/stream?objectname={src}", timeout=10) as stream:
        read_jpeg(stream)
        api.ok("/pipeline/remove", objectname=src)
        while stream.read(65536):  # fails with a timeout if the stream stays open
            pass
    assert api.get("/pipeline/stream", objectname=gray, index=9)["message"] == "invalid index"


def test_display_in_the_browser(api):
    """ImageDisplay target browser: no desktop window, the GUI streams the image it receives."""
    src, disp = api.create("Video"), api.create("ImageDisplay")
    assert api.value(disp, "target") == "window"
    api.set(disp, "target", "browser")
    api.set(src, "filename", "media/target-1080p.mp4")
    api.set(src, "loop", "true")
    api.ok("/pipeline/connect", out=src, outidx=0, **{"in": disp}, inidx=0)
    api.ok("/pipeline/start")
    api.wait(lambda: api.stats()[disp]["total_process_frame"] > 2, 20, "no frames")
    # full-size images keep up with the video (25 fps): no queue builds up;
    # paused: only the image of the held frame, then one a second
    url = f"{api.url}/pipeline/stream?objectname={disp}&max=1920&delay=15&quality=90"
    arrived = []
    stream = urllib.request.urlopen(url, timeout=10)

    def reader():
        try:
            while True:
                read_jpeg(stream)
                arrived.append(time.time())
        except Exception:
            pass  # closed below

    threading.Thread(target=reader, daemon=True).start()
    try:
        time.sleep(3)
        playing = sum(1 for t in arrived if t > arrived[0] + 1)
        assert playing >= 30, f"{playing / 2:.1f} images/s"
        api.ok("/pipeline/pause", state="on")
        time.sleep(0.5)
        t0 = time.time()
        time.sleep(2.5)
        paused = sum(1 for t in arrived if t > t0)
        assert paused <= 4, f"{paused} images in 2.5 s while paused"
    finally:
        api.ok("/pipeline/pause", state="off")
        stream.close()


def test_dump_loads_again(api, tmp_path):
    """The saved text has one command per line, and gives the same pipeline."""
    src, blur = api.create("Image"), api.create("Blur")
    api.set(src, "filename", "media/fidtest1.jpg")
    api.ok("/pipeline/connect", out=src, outidx=0, **{"in": blur}, inidx=0)
    with urllib.request.urlopen(f"{api.url}/pipeline/dump", timeout=10) as reply:
        text = reply.read().decode()
    lines = [line for line in text.splitlines() if line and not line.startswith("#")]
    assert {line.split()[0] for line in lines} == {"create", "set", "connect"}
    assert f"connect {src} 0 {blur} 0" in lines
    saved = tmp_path / "saved.txt"
    saved.write_text(text)
    with Mantle("dump-loads", saved) as m:
        assert set(m.modules()) == {src, blur}
        assert m.value(src, "filename") == "media/fidtest1.jpg"
