# movid-v2

A completely reworked version of [Movid](https://github.com/tito/Movid), the modular
computer-vision daemon written by Mathieu Virbel, Thomas Hansen and the other
Movid authors around 2010. The original was built for multitouch tables:
camera in, blob tracking, TUIO out. This project keeps that architecture —
small modules connected into a pipeline, driven over HTTP from a browser — and
brings it up to date for macOS on Apple silicon, with face tracking, ONNX face
models and video recording on top.

It is a separate project, not a drop-in update. Old pipeline files use the
same syntax, but the build, the GUI and several modules have changed.

## What changed compared to Movid

**Platform and build**

- Targets macOS on Apple silicon only. Windows and Linux support was removed.
- OpenCV 2.x → OpenCV 5 (found with `pkg-config opencv5`), C++17.
- libevent 2 instead of 1.4.
- Optional ONNX Runtime with the CoreML execution provider for the face
  models; without it they fall back to OpenCV dnn.
- SCons is still the main build (`./build.sh`); a CMake file is kept in sync.
- Python 2 scripts were ported to Python 3; tests run through `uv`.

**New modules**

- Faces: `FaceDetector` (YuNet / SCRFD), `EyeTracker`, `EyeTracker2`
  (MediaPipe iris landmarks), `MultiPersonTracker`.
- Face models: `FaceMask`, `FaceSwap`, `FaceRestore` (GFPGAN, CodeFormer,
  GPEN-256), sharing one ONNX wrapper (`OnnxModel`).
- Effects: `LaserEyes`, `ThermalScan`, `NeonGaze`, `FunhouseMirror`,
  `AsciiMirror`, `Disguise`, `GazeShooter`, `ParticleMirror`.
- Output: `VideoWriter` — H.264 / HEVC / ProRes through the VideoToolbox
  hardware encoders (via ffmpeg) or AVFoundation. When the source is a video
  file, its sound is copied into the recording and no frames are dropped.

**Existing modules**

- `Camera`, `Video` and `Image` can scale frames to 50 % or 25 % for speed.
- `Video` reopens when its file changes while the pipeline runs.
- `ImageDisplay` follows the frame size, can always be closed, and the app
  only shows a Dock icon while a window is open.
- The original modules (blob finders, trackers, filters, TUIO 1.1 / 2.0) are
  still there and were ported to the new OpenCV API.

**GUI and server**

- New browser GUI (plain ES modules, no build step): drag modules onto a
  canvas, connect ports, edit properties, live MJPEG preview of any module.
- Modules are grouped by task, the module list can be folded away, and file
  properties can be typed, dropped from Finder or picked in a file browser.
- Presets have categories you can filter on in the preset dialog.
- Fixed a crash when stopping pipelines with threaded modules, and the quit
  command now actually exits.

## Getting started

You need Xcode command line tools and Homebrew.

```sh
brew install opencv scons pkg-config ffmpeg
brew install onnxruntime        # optional, faster face models
./build.sh
./download-models.sh            # face models, ~1.5 GB
./run.sh
```

Then open <http://127.0.0.1:7500/> and load a preset (for example
*Basic filters → Camera passthrough*). See [BUILD.md](BUILD.md) for details.

Run a pipeline file without the GUI:

```sh
./build/movid -l presets/tracking-eyes.txt
```

## Layout

```
src/              daemon, pipeline and module code
src/modules/      all modules (one .cpp/.h pair each)
gui/html/         browser GUI
presets/          ready-made pipelines (prefix = topic: basic, tracking, face, fx, swap, bench, record)
data/             cascades and models (ONNX models are downloaded, not committed)
media/            sample video and images
tests/            Python integration tests
contrib/          bundled third-party libs (ptypes, libfidtrack, munkres)
docs/             pipeline file format
```

## Face models and consent

The face swap and restore models come from third parties and carry their own
licences; check them before using the output for anything public. Only swap
the faces of people who have agreed to it.

## License

Movid is distributed under the Q Public License; see [LICENSE](LICENSE) and
[AUTHORS](AUTHORS). This project keeps that licence.
