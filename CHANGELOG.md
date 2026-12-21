# Changelog

Short notes on what changed; details in git history and `docs/PLAN-*.md`.

## 2026-12-21
- SuperResolution: inputs bigger than the Apple scalers take (quality 1920x1080, low latency 1280x1280) are
  shrunk to fit instead of failing (e.g. 4K video); after a failed load its error stays visible.
- ImageDisplay: new windows start at the frame size fitted to the screen (big upscales got black borders).
- ImageDisplay `target`: window (default), browser or both. The GUI shows browser displays live in a
  foldable Displays area below the pipeline (drag to resize, fullscreen per panel).
- Preview streams keep up with the video: an image only once the last one is out (no queue, no lag,
  no frames trickling in while paused), only new images, whole images per write (were 16 KB per loop
  pass: ~3 fps at 1920 px). `quality` parameter; the Displays use 90.
- Transport keys `,` / `.`: one frame back / forward (Shift: one second), like Left / Right.
- Web server on its own thread: network, GUI files and preview streams no longer wait for the pipeline;
  API handlers run on the main thread as soon as they arrive (status: 3 ms median, was 69 ms).
- ImageDisplay always runs on the main thread (macOS windows); `use_thread` is ignored with a warning.
- Pipeline control at the right of the top bar, labelled "Pipeline": one Start / Pause / Resume button and
  Stop, fixed widths (nothing moves when texts change). One command at a time, explicit pause on/off (no
  toggles undoing each other), the state read back from the server; Space does the same. Stop clears pause.
- Main loop wakes when a module gets new input or an API call arrives, instead of every 5 ms: modules
  without their own thread are no longer capped at ~130 fps (1080p blur 122 -> 1187 fps, HDR tone map
  129 -> 1089); same CPU when playing in real time, idle when paused.
- Image filters share their input instead of cloning it when the filter only reads it and the producer
  never changes pushed images (`DataStream::setImmutable`, `modifiesInput`).
- Blur: box blur up to 15 px via `sepFilter2D` (same result; `cv::blur` is not vectorized for colour here):
  4K 3x3 in 1.5 ms instead of 11; four 4K filters in a row 27 -> 178 fps.
- ImageDisplay draws frames bigger than the window's pixels shrunk to them: 8K in a window 9 -> 35 fps.
- `scripts/benchmark.py --threads none|default|all`. Measured: the default threading (face modules and
  super resolution on their own thread) is best overall; kept (docs/PLAN-Optimization.md).
- Own thread by default also for Camera (blocking read) and FingerTipFinder (~40 ms): the GUI answers in
  5 ms / 1 ms instead of 26 / 28 ms. ProxyComposite and Tuio measured no gain and stay in the main loop.
  tracking-fingertips no longer sets `use_thread`.
- Blob producers (FingerTipFinder, FiducialFinder, HuObjectFinder, BlobCalibration) publish each frame's
  list under the stream lock (`DataStream::pushList`): no crash in the tracker when they run on their own
  thread. BlobCalibration no longer leaks its blob copies every frame.
- Modules added while the pipeline runs are started on the main thread: a threaded source pushing before
  the pipeline had started the next module could start it twice at once (abort).
- ONNX modules share the `backend` / `model_info` properties and model loading (`OnnxModel::addProperties`,
  `loadFor`). Plan item "base classes" closed: face modules already share FaceFxBase, GPU modules `vr/VrGpu`;
  sources, outputs and stream reads differ too much for a shared base to remove code.

## 2026-12-20
- Version 3.0; the GUI header shows the server's version.
- `scripts/screenshots.py` (uv group `docs`, Playwright): GUI shots and zoomed module outputs into
  `docs/images/` for the README; `scripts/benchmark.py`: fps of typical pipelines (8K decode / transcode,
  face models, swaps). README: screenshots, module examples, performance table, GPU/VR modules and InfoOverlay.

## 2026-12-18
- Modules classified (`MODULE_CLASSIFY`): task category (source, filter, detection, tracking, face-fx,
  output, utility), engine (cpu, gpu, onnx) and preset tags, in `/factory/list`. GUI: node colours from the
  category, GPU/ONNX badges, tag filter in the module list.

## 2026-12-17
- Version 2.3.
- HDR: Video detects HDR10/PQ, HLG and Dolby Vision; `hdr` = sdr (macOS tone map) / keep (10-bit) / raw.
- ToneMap module: HDR → SDR on the GPU, exposure in f-stops, auto exposure + compensation,
  BT.2390 / Hable / ACES / AgX / Reinhard / Mobius, presets. Presets basic-hdr-tone-map, record-hdr-to-sdr.
- 10-bit (x420) frames in Frame, ProxyComposite and the VR kernels; `scripts/make-hdr-clips.py`.
- `feature/vr-face-swap` merged into main; plan split into short entries + `docs/PLAN-*.md`.
- Tests redone: C++ unit tests (`build/mantle-tests`: Frame, ToneMap and VR kernels, settings, presets) and
  pytest runs of every preset, headless; missing models or media skip with a note.
- Fixes found by them: errors opening a video or camera now show in the GUI, exit code 1 when a pipeline
  file fails to load, VRFaceUnwarp `lens` auto after a reset or manual edit, calibration presets got no image.
- Code clean-up: Windows code, CMake, doxygen and ptypes removed (standard C++ threads); web server split out
  of `mantle.cpp` into `src/server/`; copied code in the face and GPU modules shared.
- 14 simple modules merged into 7: ColorSpace, ColorRange, Levels, Morphology, Blur, Mask, Transform (old names
  still load); image filters have one output, grayscale results no longer go to a separate `image8` port.
- Pipeline files: `create`, `set`, `connect` without the word `pipeline` in front (old files still load).
- Presets: 17 near-duplicates removed, 5 simple ones added (face-age, face-expression, basic-transform, basic-mask,
  basic-info-overlay); swap-camera + swap-video are now swap-image, face-edit-camera is face-edit.
- Preset tags (`# tags:`) with a filter in the GUI; most presets load with the camera or media/target-1080p.mp4.
- GpuTransform `preset`: rotate, mirror, one half (VR eye), zoom.
- Fix: Apple super resolution failed on videos whose scaled height is not a multiple of 4.
- FaceEdit ~8x faster (1.1 s -> ~0.15 s per face): LivePortrait rewritten for CoreML by
  `scripts/optimize-liveportrait.py` (run by download-models.sh). Live, the edit follows the face at full frame rate.
- FaceEdit `preset`: 13 ready-made expressions (big_grin, sad, angry, surprised, kiss, duck_face, crazy...).
- FaceMesh: 478-point 3-D face mesh with irises (MediaPipe, ~2 ms per face on the CPU), drawn as wireframe, contours,
  points or shaded mask; points go on as `mesh478`. Presets face-mesh, fx-mesh-mask.
- FaceTexture: paints tiger, skull, clown, zombie, cyborg, makeup or an own PNG (MediaPipe UV layout) onto faces,
  following the mesh, ~5 ms. Preset fx-face-paint.
- FaceWarp: big eyes, slim jaw, big head, swirl... bends faces along the mesh, 1-4 ms, 14 ready-made faces. Preset fx-face-warp.
- FaceMesh measures expressions (open mouth, smile, kiss, raised brows, blink, wink); new `trigger` / `trigger_mode` on
  FaceWarp, FaceAge, FaceEdit and LaserEyes react to them. Presets fx-mouth-pop-eyes, fx-mouth-lasers, fx-wink-face,
  face-expression-values.
- FaceAge: ~5x faster (0.47 → 0.1 s per face), model in one pass instead of nine (`scripts/optimize-face-age.py`), `quality` =
  fast / full / original; live, the aging follows the face instead of fading out when it moves.
- FaceEdit, FaceAge: setting `wait` is now `every_frame` (old files still load).
- Blob modules renamed: BlobTrackerGreedy, BlobTrackerMunkres, BlobCalibration, BlobJustify (old names still load).
- Fixes: BlobJustify output could not be connected, `/pipeline/gui` could stop the program, blank preview for
  videos decoded by OpenCV, bad connections refused by the API, setting limits with decimals.

## 2026-12-15
- SuperResolution module: VideoToolbox (quality, low latency), Real-ESRGAN, BSRGAN, UltraSharp,
  UltraMix, TSPAN, RealBasicVSR; per-model settings shown only for the active model.
- OnnxModel: values for free input dims; GUI `show_if` with alternatives (`a|b`, `!=`).

## 2026-12-11
- Hard-angle tracking: per-eye tiles, head detector, FaceLandmarks (HRFFA), HeadPose (HFHPE).
- FaceAge (FRAN) and FaceEdit (LivePortrait); camera presets for face edit and head pose.
- OnnxModel: free dims pinned for CoreML, own CoreML cache per model.
- Video: frame-exact seek/step, in/out range, transport bar in the GUI.
- VR swap presets detect per eye; record VR swap to HEVC from the GPU frame.

## 2026-12-10
- VR: projection core (equirect, fisheye, equisolid, flat; SBS/TB), VRFaceUnwarp/VRFaceRewarp on the GPU.
- FaceDetector landmark smoothing (One-Euro), FaceSwap colour match, Video playback speed.
- VideoWriter falls back to HEVC above 4096x2304.

## 2026-12-09
- GPU frame path: VideoToolbox decode → Metal → VideoToolbox encode; GpuTransform, proxy
  processing with ProxyComposite.
- CoreML backends, per-model settings and profiles, InfoOverlay, auto-rotate in FaceDetector.
- GUI: module errors, reset to default, live values, sections; pause holds and re-runs a frame.
- Models out of git (`scripts/download-models.sh`); sources formatted with clang-format.

## 2026-12-06
- GitHub Actions upgraded; first PLAN.md.

## 2026-12-04
- Project renamed to MANTLE: `namespace mantle`, no `mo` prefix, `#pragma once`, dead code removed.
- Export pipelining (frames overlap between threaded modules), bypass for any module (GUI, B key).
- VideoWriter: ProRes fix, fast codecs (mjpeg, utvideo, ffv1, raw), progress/ETA, valid file on early stop.
- Presets flattened into `presets/<topic>-<name>.txt`; user save slots no longer tracked.
- Tests reduced to integration tests; clang-format and safe clang-tidy fixes.
- Install layout, packaging, GitHub build workflow; README, AUTHORS, LICENSE and third-party licences.
- Legacy jQuery GUI removed.

## 2026-12-03
- Face AI modules on ONNX Runtime: FaceMask, FaceRestore, FaceSwap.
- VideoWriter: H.264 / HEVC / ProRes via VideoToolbox, AVFoundation or software, source audio copied.
- GUI: preset categories, module groups, file picker; presets 31–51 (restore, swap, bench, record).
- Fixes: crash on stop, Dock icon, window and preview bugs; ONNX models out of git, download script.

## 2026-11-12 - 2026-12-03
- Eye and face tracking: EyeTracker (Haar), EyeTracker2 (MediaPipe iris landmarks), FaceDetector
  (YuNet, bundled with its MIT licence), MultiPersonTracker, shared FaceTrackerBase / FaceUtils.
- Face effects on FaceFxBase: LaserEyes, ThermalScan, NeonGaze, FunhouseMirror, AsciiMirror,
  Disguise, GazeShooter (game), ParticleMirror.
- Port to OpenCV 5: Calibration (cv::Subdiv2D), FiducialFinder, FingerTipFinder and
  HuObjectFinder working again; WindowSize helper for macOS.
- Presets: camera 01–30 (basics, blobs, eye trackers, face detector, face mask, detector
  comparison, all effects).
- Web GUI: port types and colours in the graph editor, larger canvas and properties panel rework.

## 2025-11-01
- Test suite set up: Python integration tests (API, tracking pipeline), C++ unit tests, GUI test page.

## 2025-10-31 — First iteration of the remake
- Core moved from the OpenCV C API (IplImage) to `cv::Mat`; ImageFilterModule and the filter
  modules rewritten.
- New web GUI (graph editor on canvas, properties panel, REST API client) replacing the Flash GUI.
- TUIO 2 and TUIO output reworked, OSC fixes; old MSVC projects and WOscLib removed.

## 2025-10-21 — Start of the remake
- Imported the original Movid code base (pipeline, modules, Flash/jQuery GUI, presets) as the
  starting point.
