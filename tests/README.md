# Tests

```sh
./run.sh test                  # build, unit tests, integration tests (uses uv)
./run.sh test -k swap          # arguments go to pytest
./build/mantle-tests tonemap   # only the unit tests whose name contains "tonemap"
```

No test opens a window or the camera. A model or media file that is not on the
machine skips the test with a note; it never fails it.

| Path                           | What it covers                                                        |
|--------------------------------|-----------------------------------------------------------------------|
| `unit/test_frame.cpp`          | NV12 / x420 / BGRA conversion, scaling, rendering, proxy composite     |
| `unit/test_tonemap.cpp`        | PQ / HLG reference levels, tone curves, exposure, output encoding      |
| `unit/test_vr.cpp`             | VR projections; Metal unwarp / rewarp against the CPU maths            |
| `unit/test_properties.cpp`     | property types, `show_if`, choices, reset, presets, per-model settings |
| `integration/test_presets.py`  | every preset runs headless: frames reach every module, no errors       |
| `integration/test_tracking.py` | blob tracking end to end, TUIO messages received over UDP              |
| `integration/test_api.py`      | the HTTP API: every module, start/stop, settings, GUI `show_if`, transport |
| `integration/mantle.py`        | starts/stops mantle; `headless()` rewrites a pipeline for the tests     |
| `fixtures/`                    | pipelines used by tests, including invalid ones                       |

`headless()` drops the ImageDisplay modules, plays `media/target-1080p.mp4` in
place of the camera, and sends recordings to a temporary folder. Logs are in
`build/test-logs/`.

Unit tests use the small harness in `unit/test.h` (`TEST`, `CHECK*`, `SKIP`); add
new files to `unit_src` in `SConstruct`.

When adding tests:
- Wait for a condition (`Mantle.wait`), never for a fixed time.
- Compare GPU results with an independent reference (a standard, CPU maths), not
  with a copy of the kernel. A new Metal kernel needs a unit test.
- A new preset is tested automatically.
