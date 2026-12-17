"""The HTTP API: build, connect and run a pipeline, settings, transport."""

import json
import shutil
import subprocess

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
    assert {"Video", "GrayScale", "FaceDetector", "ToneMap"} <= set(names)
    for name in names:
        mid = api.create(name)
        assert api.modules()[mid]["name"] == name
        api.ok("/pipeline/remove", objectname=mid)
    assert api.modules() == {}


def test_build_run_stop(api):
    vid, gray = api.create("Video"), api.create("GrayScale")
    api.set(vid, "filename", "media/blob.avi")
    api.ok("/pipeline/connect", out=vid, outidx=0, **{"in": gray}, inidx=0)
    assert api.modules()[vid]["outputs"][0]["links"] == [{"module": gray, "input": 0}]
    for _ in range(3):  # restarting works and starts counting again
        api.ok("/pipeline/start")
        api.wait(lambda: api.stats()[gray]["total_process_frame"] > 2, 20, "no frames")
        api.ok("/pipeline/stop")
        assert api.get("/pipeline/status")["status"]["running"] == 0


def test_errors(api):
    assert api.get("/pipeline/create", objectname="NoSuchModule")["success"] == 0
    assert api.get("/pipeline/set", objectname="nobody", name="a", value="b")["success"] == 0
    assert api.get("/pipeline/preset/load", name="../README")["success"] == 0


def test_refused_connections(api):
    vid, gray, tracker = api.create("Video"), api.create("GrayScale"), api.create("GreedyBlobTracker")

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
    api.set(vid, "filename", "media/blob.avi")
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
