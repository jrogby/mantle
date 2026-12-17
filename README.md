# MANTLE

**M**odular **A**ccelerated **N**eural **T**racking & **L**ayered **E**ffects

> **Real-time vision, ML inference, camera and video pipelines, built natively for Apple silicon.**

![macOS](https://img.shields.io/badge/macOS-Apple%20silicon-black?logo=apple)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus)
![OpenCV 5](https://img.shields.io/badge/OpenCV-5-5C3EE8?logo=opencv)
![ONNX Runtime](https://img.shields.io/badge/ONNX%20Runtime-CoreML-005CED?logo=onnx)
![License: QPL 1.0](https://img.shields.io/badge/license-QPL%201.0-blue)

---

## About

* **Neural inference in real time:** face detection, iris landmarks, face swapping and face restoration run through ONNX Runtime with Apple's
  **CoreML execution provider** (Neural Engine / GPU), with automatic fallback to OpenCV dnn.
* **Composable node pipelines:** chain cameras, video files, ML nodes and visual effects like Unix pipes, and control them live over HTTP from any browser.
* **Hardware encoding without dropped frames:** record to **H.264, HEVC or ProRes** through VideoToolbox or AVFoundation. When the source is a video file, every frame is processed and its sound is copied into the recording.
* **Built for modern macOS:** C++17, OpenCV 5 and libevent 2, tuned for M-series chips.

---

## Architecture

MANTLE processes video as a directed graph of small C++ modules. Frames enter
through a source, pass through detectors and effects, and leave through a
display window, a video encoder or the network (TUIO). The graph can be changed
while it runs, from the web GUI or the JSON HTTP API.

```text
┌──────────┐     ┌────────────────┐     ┌─────────────────┐     ┌───────────────┐
│  Camera  │ ──▶ │  FaceDetector  │ ──▶ │   FaceRestore   │ ──▶ │  VideoWriter  │
└──────────┘     │ (YuNet/SCRFD)  │     │ (GFPGAN / ONNX) │     │ (ProRes/HEVC) │
                 └────────────────┘     └─────────────────┘     └───────────────┘
                         │                        │
                         ▼                        ▼
                 ┌──────────────┐         ┌──────────────┐
                 │  EyeTracker  │ ──────▶ │  LaserEyes   │
                 │ (MediaPipe)  │         │   (Effect)   │
                 └──────────────┘         └──────────────┘
```

Modules with `use_thread` run in their own thread. While a `VideoWriter`
records a video file, the pipeline switches to export mode: every frame
carries its frame number, modules work on different frames at the same time,
and nothing is skipped. Any module can be **bypassed** (key `B` in the GUI) to
pass its input straight through.

### GUI and server

- The browser GUI is plain ES modules with no build step. Drag modules onto a
  canvas, connect ports, edit properties and see a live MJPEG preview of any
  module.
- Modules are grouped by task, the module list can be folded away, and file
  properties can be typed, dropped from Finder or picked in a file browser.
- The preset dialog filters on category and tags, and loads most presets with
  the camera or a video. Ten save slots keep your own pipelines.
- Video files get a transport bar: frame-exact seek and step, jump to a time,
  in/out points, and recording of just the in → out range
  ([gui/html/README.md](gui/html/README.md)).
- Every GUI action is a plain HTTP call (`/pipeline/create`, `/pipeline/set`,
  `/pipeline/connect`, `/pipeline/stats`, `/pipeline/transport`, ...), so pipelines can be scripted
  too. The server only listens on localhost.

---

## Built-in modules

### Sources and output

| Module          | What it does                                                                                                  |
|-----------------|---------------------------------------------------------------------------------------------------------------|
| `Camera`        | Live frames from a webcam or camera, optionally scaled to 50 % / 25 %                                         |
| `Video`         | Plays a video file as the source, optionally looping; reopens when the file changes                           |
| `Image`         | Repeats a still image as the source                                                                           |
| `ImageDisplay`  | Shows the image in a desktop window (Dock icon only while a window is open)                                   |
| `VideoWriter`   | Records to a file: H.264 / HEVC / ProRes (VideoToolbox), MJPEG, UtVideo, FFV1 or raw; copies the source sound |
| `Dump`          | Logs incoming data to the console for debugging                                                               |
| `Tuio`, `Tuio2` | Send blobs and markers as TUIO 1.1 / 2.0 over OSC/UDP                                                         |

### Neural tracking and face models

All ONNX models share one wrapper (`OnnxModel`) running on CoreML.

| Module               | What it does                                                                           |
|----------------------|----------------------------------------------------------------------------------------|
| `FaceDetector`       | Face detection (YuNet / SCRFD) with landmarks and IDs; per-eye VR tiles, head detector |
| `FaceLandmarks`      | 68 landmarks from the head crop (HRFFA), robust at extreme angles                      |
| `FaceMesh`           | 478-point 3-D face mesh with irises (MediaPipe, ~2 ms), expressions (smile, open mouth, wink...) that trigger face effects |
| `HeadPose`           | Full-range head yaw/pitch/roll (HFHPE); fades face effects at hard angles              |
| `EyeTracker`         | Eyes, irises and gaze direction of one person                                          |
| `EyeTracker2`        | Precise iris and eyelid landmarks with gaze (MediaPipe iris model)                     |
| `MultiPersonTracker` | Several people with IDs, irises and gaze                                               |
| `FaceMask`           | Per-face masks that keep hands, hair and glasses in front                              |
| `FaceSwap`           | Swaps faces to an identity from an image or a live source (inswapper)                  |
| `FaceRestore`        | Sharpens and restores faces (GFPGAN, CodeFormer, GPEN-256)                             |
| `FaceAge`            | Makes faces older or younger (FRAN, ~0.1 s per face, beside the video)                 |
| `FaceEdit`           | Changes expressions and head rotation (LivePortrait, ~0.15 s per face, beside the video) |

### Upscaling

| Module            | What it does                                                                                          |
|-------------------|-------------------------------------------------------------------------------------------------------|
| `SuperResolution` | Video upscaling: Apple VideoToolbox (quality / low latency), Real-ESRGAN, BSRGAN, TSPAN, RealBasicVSR |

### HDR

| Module    | What it does                                                                                                              |
|-----------|---------------------------------------------------------------------------------------------------------------------------|
| `ToneMap` | HDR to SDR on the GPU: exposure in f-stops, auto exposure with compensation, BT.2390 / Hable / ACES / AgX / Reinhard / Mobius curves, looks as presets |

`Video` detects HDR sources (HDR10/PQ, HLG, Dolby Vision through its base
layer). Its `hdr` setting picks what happens: `sdr` (default) lets macOS tone
map to SDR while decoding, `keep` passes 10-bit frames to `ToneMap` (see
`presets/basic-hdr-tone-map.txt` and `presets/record-hdr-to-sdr.txt`), `raw`
decodes without conversion. There is no learned HDR→SDR model good enough for
video yet (published ones target still photos and flicker), so the "models" are
Apple's conversion and the shader operators. No HDR clips ship with MANTLE;
`uv run scripts/make-hdr-clips.py` writes synthetic HDR10 and HLG test clips
(a test chart, and a sample clip expanded to HDR) into `media/`.

### Layered effects

| Module           | What it does                                           |
|------------------|--------------------------------------------------------|
| `FaceWarp`       | Big eyes, slim jaw, alien, swirl...: bends the face along FaceMesh's points, can react to expressions |
| `FaceTexture`    | Paints a tiger, skull, clown, zombie, cyborg, makeup or your own PNG onto the face; follows the mesh |
| `LaserEyes`      | Laser beams from the eyes in the direction you look    |
| `NeonGaze`       | Paint glowing neon trails with your gaze               |
| `GazeShooter`    | Game: shoot drifting rocks with laser eyes by looking  |
| `Disguise`       | Drawn-on hats, glasses and masks that follow your head |
| `ThermalScan`    | Sci-fi thermal camera with face lock-on                |
| `FunhouseMirror` | Funhouse warps on your face: big head, swirl, ripple   |
| `AsciiMirror`    | Live ASCII art / Matrix glyph rain of the camera       |
| `ParticleMirror` | Your image as thousands of particles that react to you |

### Image processing

| Group                | Modules                                                                   |
|----------------------|---------------------------------------------------------------------------|
| Color and tone       | `ColorSpace`, `Levels`                                                    |
| Blur and edges       | `Blur` (also high-pass), `Canny`                                          |
| Morphology           | `Morphology` (erode, dilate, open, close), `DistanceTransform`            |
| Threshold and masks  | `Threshold`, `ColorRange`, `Mask`, `BackgroundSubtract`                   |
| Geometry and combine | `Transform` (crop, flip), `Combine`                                       |

### Blob and marker tracking (from Movid)

| Module               | What it does                                         |
|----------------------|------------------------------------------------------|
| `BlobFinder`         | Finds white regions and outputs them as blobs        |
| `BlobTrackerGreedy`  | Stable blob IDs by nearest-neighbour matching        |
| `BlobTrackerMunkres` | Stable blob IDs by optimal (Hungarian) matching      |
| `BlobJustify`        | Shifts, scales or rotates blob positions             |
| `BlobCalibration`    | Maps blob positions from camera to screen            |
| `FiducialFinder`     | reacTIVision fiducial markers: id, position, angle   |
| `FingerTipFinder`    | A hand's fingertips and palm center                  |
| `PeakFinder`         | Finds and boxes the brightest spots                  |
| `HuObjectFinder`     | Recognizes registered shapes by contour (Hu moments) |

`./build/mantle -i <Module>` prints a module's inputs, outputs and properties.

---

## Quick start

You need Xcode command line tools and Homebrew.

```bash
xcode-select --install
brew install opencv scons pkg-config ffmpeg
brew install onnxruntime        # optional: face models on CoreML instead of the CPU
brew install uv                 # optional: integration tests

git clone https://github.com/<owner>/mantle.git
cd mantle
./build.sh
scripts/download-models.sh            # face models, ~1.5 GB
./run.sh
```

Open <http://127.0.0.1:7500/> and load a preset, for example
*Basic filters → Camera passthrough*.

Start with a pipeline already loaded (arguments after `run` go to `mantle`):

```bash
./run.sh start -l presets/tracking-eyes.txt
./build/mantle -l presets/tracking-eyes.txt -n    # same, without the web server
```

### run.sh

`./run.sh [command] [args]` is the everyday entry point:

| Command           | What it does                                                            |
|-------------------|-------------------------------------------------------------------------|
| `start` (default) | Build if needed, then start MANTLE; extra args are passed to `mantle`   |
| `build`           | Build with SCons via `./build.sh` (`--clean`, `--debug` pass through)   |
| `rebuild`         | Clean, then build                                                       |
| `test`            | Build, run the unit tests, install Python deps with uv, run the integration tests (arguments go to pytest) |
| `sync`            | Install Python deps only (`uv sync`)                                    |
| `format`          | clang-format all sources in `src/`                                      |
| `lint`            | clang-tidy over `src/` (uses `build/compile_commands.json`)             |
| `help`            | Show the command list                                                   |

`MANTLE_PORT` sets the HTTP port (default 7500), e.g.
`MANTLE_PORT=7600 ./run.sh`.

### Presets

`presets/` holds ready-made pipelines, named by topic: `basic-`, `tracking-`,
`face-`, `fx-`, `swap-`, `bench-` and `record-`. The first lines of a preset
(`# title:`, `# category:`, `# description:`, `# tags:`) are shown in the GUI.
`# source: camera, video` lets the GUI load the preset with a camera or with
`media/target-1080p.mp4`. The file format is described in [docs/PIPELINE_CONFIG.md](docs/PIPELINE_CONFIG.md).

---

## Building

```bash
./build.sh            # release build
./build.sh --debug    # debug symbols
./build.sh --clean    # clean first
./build.sh --test     # build, then run the tests
```

The binary ends up in `build/mantle`. `./run.sh build` / `./run.sh rebuild`
do the same through the runner.
`./build.sh` calls SCons. Release builds target every Apple silicon Mac
(`-mcpu=apple-m1`); tune for your own machine with `scons mcpu=apple-m3`.

| Optional package | Used for                                                                                             |
|------------------|------------------------------------------------------------------------------------------------------|
| `onnxruntime`    | Runs the face models on CoreML (Neural Engine / GPU). Without it they run on OpenCV dnn, on the CPU. |
| `ffmpeg`         | `VideoWriter` with the VideoToolbox encoders, and copying sound into recordings.                     |
| `uv`             | Integration tests (pytest).                                                                           |

OpenCV must be found by `pkg-config opencv5`. The Homebrew build includes the
contrib modules (`xobjdetect` is needed by the eye trackers).

The build writes `build/compile_commands.json` for editors and clang-tidy.

### Models

The ONNX face models are too large for git. Fetch them with:

```bash
scripts/download-models.sh            # everything
scripts/download-models.sh swap       # only files matching "swap"
```

Existing files with the right size are skipped. `face_mask_occluder.onnx`
(used by `FaceMask` in occluder mode) has no public download and has to be
copied into `data/models/` by hand.

### Command line

```
./build/mantle [options]

  -l, --pipeline <file>   load a pipeline file at start
  -P, --port <port>       HTTP port (default 7500)
  -n, --no_http           no web server
  -g, --guidir <dir>      serve the GUI from another directory
  -t, --test              stop on the first error
  -i, --info <module>     print a module's inputs, outputs and properties
```

---

## Installing a release

Releases are built by GitHub Actions (`.github/workflows/build.yml`) for every
`v*` tag and published as `mantle-<version>-macos-arm64.tar.gz`
(`scripts/package.sh` builds the same archive locally):

```text
bin/mantle                     the daemon
bin/mantle-download-models     fetches the face models
share/mantle/gui/html          browser GUI
share/mantle/presets           built-in presets
share/mantle/data              cascades and small bundled models
share/mantle/media             sample media used by presets
```

The runtime libraries come from Homebrew:
`brew install opencv onnxruntime libevent cjson liblo ffmpeg`.

`bin/mantle` finds `share/mantle` relative to itself. Your own data goes to
`~/Library/Application Support/MANTLE`:

| Path             | Contents                                                           |
|------------------|--------------------------------------------------------------------|
| `presets/*.txt`  | your own presets; listed next to the built-in ones, same name wins |
| `presets/slots/` | the GUI save slots                                                 |
| `data/models/`   | models fetched by `mantle-download-models`                         |

Relative file names in pipelines (`media/...`, `data/models/...`) are looked up
in the working directory, then in the user directory, then in `share/mantle`.
`MANTLE_HOME` and `MANTLE_USER_DIR` override both locations. When run from the
source tree, everything stays in the repository as before.

---

## Tests

```bash
./run.sh test
```

C++ unit tests (GPU kernels, settings) and Python integration tests that run
`build/mantle` headless with every preset; no windows, no camera. Presets whose
models or media are not on the machine are skipped with a note; see
[tests/README.md](tests/README.md).

---

## Contributing

Bug reports and patches are welcome.

**Help wanted**

- **Linux support.** MANTLE currently targets macOS on Apple silicon only.
  Contributions that make it build and run on Linux (V4L2 capture, CUDA or
  ROCm execution providers for ONNX Runtime, VAAPI/NVENC encoding) are very
  much appreciated — I don't have a Linux machine with a powerful GPU to
  develop on right now.
- **Docker.** A container image with hardware-accelerated inference and
  encoding would be nice to have in the future.

**Before sending a change**

- Build with `./build.sh` and check there are no new warnings.
- Format with `./run.sh format` (clang-format) and check `./run.sh lint` (clang-tidy) for new findings. Never reformat `contrib/`.
- Run `./run.sh test`.
- If you touched a module, load a preset that uses it and check it starts, runs and stops cleanly. Stop/start a few times — most crashes so far were in teardown.

**Code style**

- All code lives in `namespace mantle`; headers use `#pragma once`.
- Modules log through `LOGM(level, ...)` and report problems with `setError()` rather than aborting.
- Put a short comment at the top of each module file saying what it does and how its inputs and outputs are meant to be connected.

**Writing a module**

1. Add `src/modules/YourModule.{h,cpp}`, deriving from `Module` (or
   `ImageFilterModule` for a simple image in → image out filter).
2. Use `MODULE_DECLARE(Name, "native", "One-line description")` and declare
   inputs, outputs and properties in the constructor.
3. Register it in `src/Factory.cpp` and add the source to
   `SConstruct`.
4. Add a one-liner and a group for it in `gui/html/js/modulegroups.js` so it
   shows up in the right place in the GUI.
5. Add a preset `presets/<topic>-<name>.txt` if it is useful on its own.

Modules with `use_thread = true` read input streams from their own thread.
Always take the stream lock while reading, and copy what you need before
releasing it.

---

## Face models and consent

The face swap and restore models come from third parties and carry their own
licences, several of them non-commercial only; see
[LICENSES.md](LICENSES.md). Only swap the faces of
people who have agreed to it.

---

## Project layout

```text
src/              daemon, pipeline and module code
src/server/       web server: HTTP API, presets, file picking, preview stream
src/modules/      all modules (one .cpp/.h pair each)
gui/html/         browser GUI
presets/          ready-made pipelines
data/             cascades and small models (large ONNX models are downloaded)
media/            sample video and images
tests/            Unit tests (C++) and integration tests (Python)
scripts/          release packaging
contrib/          bundled third-party libs (libfidtrack, munkres)
docs/             pipeline file format
```

---

## History

MANTLE started as a rework of [Movid](https://github.com/tito/Movid)
(*Modular Open Vision Interaction Daemon*), written around 2010 by Mathieu
Virbel, Thomas Hansen and the other Movid authors. The original was built for
multitouch tables: camera in, blob tracking, TUIO out. MANTLE keeps that
architecture — small modules connected into a pipeline, driven over HTTP from a
browser — and brings it up to date for macOS on Apple silicon, with face
tracking, ONNX face models and video recording on top.

It is a separate project, not a drop-in update. Old pipeline files use the same
syntax, but the build, the GUI and several modules have changed.

**What changed compared to Movid**

- Targets macOS on Apple silicon only; Windows and Linux support was removed.
- OpenCV 2.x → OpenCV 5, C++17, libevent 2 instead of 1.4.
- Optional ONNX Runtime with the CoreML execution provider for the face models.
- Python 2 scripts were ported to Python 3; tests run through `uv`.
- New modules: face and eye tracking, face mask / swap / restore, the effects, and `VideoWriter`.
- `Camera`, `Video` and `Image` can scale frames; `Video` reopens when its file changes; `ImageDisplay` follows the frame size and can always be closed.
- The original modules (blob finders, trackers, filters, TUIO 1.1 / 2.0) were ported to the new OpenCV API.
- New browser GUI, module bypass, export mode for frame-exact recordings, and fixes for crashes when stopping pipelines with threaded modules.

---

## License

MANTLE is a modified version of Movid and is distributed under the [Q Public License 1.0](LICENSE), like the original; see [AUTHORS](AUTHORS).
Third-party components keep their own licenses, see [LICENSES.md](LICENSES.md).
