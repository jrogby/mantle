# MANTLE plan

Done and removed from this list (see git history): 1.1 VideoToolbox decode, 1.2 auto-rotation,
2.2 GPU frame path (decode → `Frame` → Metal → VideoToolbox encode, proxy processing),
3.1 settings tied to the loaded model (groups, per-model memory, model profiles).

## Current: VR face swap (branch `feature/vr-face-swap`)
Goal: a robust, fast swapper for hard angles that swaps at least two people at once, each to
their own source identity, on SBS VR footage (≥ 4 swaps per frame).

- Model choices and graph: [docs/FACE-SWAP-MODEL-SELECTION.md](docs/FACE-SWAP-MODEL-SELECTION.md)
  (copy of ml-models-ops `catalog/face-swap/mantle-model-selection.md`).
- Projection core and VR modules: [docs/VR-MODULES-PLAN.md](docs/VR-MODULES-PLAN.md).

Build order (model selection §9):
1. `src/vr/` projection core + `VRFaceUnwarp`/`VRFaceRewarp` emitting a crop **atlas**.
2. `StereoPair`: L↔R matching, disparity, distance tiers, identity routing (`identity_map`).
3. `HeadPose` (6DRepNet360) + per-stereo-track gate with hysteresis.
4. `FaceSwap`: profile fields `embedding`/`input_size`/`batch_sizes`; HyperSwap and AlphaFace presets; `max_face` for size routing.
5. `StereoHarmonize`: shared colour transfer, mask EMA, far-tier transfer, then mesh-warp and detail transfer.
6. Benchmark (model selection §8); decide AlphaFace as default and the 512 near path.
7. Fold the projection into the alignment/paste-back warp in `FaceFxBase`; retire the atlas resample.

Status 2026-12-10 (step 1 done, phase-1 atlas):
- `src/vr/`: projection core (equirect, fisheye equidistant/equisolid with oval image circle, flat; mono/sbs/sbs_rl/tb), Metal unwarp/rewarp kernels, lens auto-detection (`Probe`).
- `VRFaceUnwarp` (GPU, ~0.6 ms) → face modules on the atlas → `VRFaceRewarp` (GPU, ~1.5 ms at 4320x2160). Preset `presets/swap-vr.txt`.
- Measured, fisheye 4320x2160 @ 50 fps: detect + unwarp + fine detect + mask keep 50 fps; swap ~36 ms and GPEN restore ~40 ms per frame (both eyes) → ~14 fps. Next speed win: one model call for both eyes (batch 2), or hero-eye restore + detail transfer.
- Fisheye FOV from stereo is low/medium confidence (~222° on the test clip); equirect is reliable.

Scope (answered 2026-12-10): one person seen by both eyes first; 1440p–2160p SBS common, up to 5.7K; non-commercial, warn about licences.

Open questions (model selection, end): two people or one person × two eyes; target lenses and
resolutions; personal use or distributed (licences).

Findings from the 2D test runs (input for a settings helper later):
- GPEN-256 on `coreml_gpu`: least flicker, fastest restore. Landmark smoothing 0.5 removed eye flicker/ghosting.
- Without restore, inswapper_128 output is too blurry on a 720p face.
- Swap seams on cheeks: fixed with `color_match`. Some flicker/ghosting remains on the hard clip.

## Current: robust detection at hard angles + face editing (2026-12-11)
Goal: tracking that is not lost at hard angles (2D and VR), then a camera preset with face editing.
Research: ml-models-ops `catalog/head-pose/README.md` and the 2026-12-11 updates in face-detection,
face-landmarks, face-parsing, face-swap, face-editing.

Measured (Python prototype, CPU):
- VR fisheye `target-vr-71933` (201 frames): YuNet on the whole SBS frame squeezed into 640 px
  misses 20 frames (330–385, 830–935); per eye it misses 0 (L) / 3 (R, far profile). SCRFD,
  YOLOv9-t and DEIMv2-S head detectors per eye miss none. Main fix: detect per eye.
- Head detectors are not more robust to roll than YuNet (trained upright); their gain is
  profile/back views. Roll stays with auto-rotate and landmark tracking.
- HFHPE vitt 128 agrees with 6DRepNet360 within ~5–8° yaw; the 64 px variant drifts.

Models (`~/ml-models`, linked into `data/models`): YOLOv9-t Wholebody34 (MIT, 8 MB), DEIMv2
HGNetV2-N / DINOv3-S Wholebody49, HRFFA hg0/vitt 68 pts + visibility, HFHPE vitt/hgnetv2 ypr+κ,
6DRepNet360, FRAN (age, 1024 px), LivePortrait (FaceFusion export). Licences: HFHPE/HRFFA
weights not stated, FRAN MIT per FaceFusion, LivePortrait MIT, 6DRepNet360 research data.

Build order (1–6 done 2026-12-11):
1. ✅ `FaceDetector`: `tiles` (whole / per eye SBS / TB / 2x2) and an optional head detector that
   keeps tracks alive (head-only faces carry `head_*`, no landmarks). C++ on `target-vr-71933`:
   whole frame loses the face in 18/201 frames, `tiles sbs` in 0 (+ yolov9_t: both eyes in all).
2. ✅ `FaceLandmarks` (HRFFA): 68 points + visibility on the head (or enlarged face) crop, fills the
   5 points for head-only tracks, One-Euro smoothing per ID. ~14 ms on CoreML (batch 1).
3. ✅ `HeadPose` (HFHPE hgnetv2 default, vitt / 6DRepNet360 selectable): `head_yaw/pitch/roll`, κ,
   `pose_weight` fade; FaceSwap/FaceRestore/FaceAge/FaceEdit scale their blend by it.
4. ✅ `FaceAge` (FRAN): age + target age, worker thread (~0.45 s/face, CoreML fp16), difference mode.
5. ✅ `FaceEdit` (LivePortrait): FaceFusion's sliders, worker thread (~1.1 s/face: generator's 3-D
   warp runs on the CPU).
6. ✅ Presets `face-edit-camera`, `tracking-head-pose-camera`; VR swap presets per eye + heads.
7. Later: stereo-triangulated HRFFA points for VR near tier (metric pose + distance), SegFace export,
   faster LivePortrait (generator split so the warp is not the only CPU part; or a smaller generator),
   age estimation for FaceAge.

## 2.1 Threading performance
- Measure: no modules threaded / some / all threaded.
- Compare fps, per-module millis, latency.
- Change default threading if another mode wins.

## 2.3 Framework: refcounted frames, no clone()
- Sources publish new refcounted `cv::Mat` per frame; consumers take shallow copies instead of `clone()`.
- `ImageFilterModule::update()` still clones every input frame.
- Open question: good idea? Check that no module writes into its input in place.

## 4.1 Categorize modules with base classes
- Not treat all modules as equal, but categorize them with base classes. This will make it easier to find and use modules that do similar things.
- Some modules may do multiple things, so they can inherit from multiple base classes. For example, a module that does face detection and face morphing can inherit from both `FaceDetectionModule` and `FaceMorphingModule`.
- Some modules are shader based, some are CPU based, some are GPU based, some are hybrid. We can have base classes for these as well, so that we can find and use modules that do similar things.
- For example, all modules that do face detection should inherit from a base class `FaceDetectionModule` or simply `DetectionModule`. This will make it easier to find and use modules that do similar things, let UI have a list of all modules that do face detection, different icons and so on.
- With grouped settings in each module we can also reduce the number of modules, for example the simple modules like 'Erode', 'Dilate', 'Blur' can be grouped into a single module with a setting to choose which operation to perform. This will make it easier to find and use modules that do similar things.

## Later
- New imgui like my other multigrid project, with better layout, graph editor, and more features.
- More shader modules, e.g. for color grading, LUTs, and other effects. (also from my other multigrid project)
- Can performance for ML modules be improved by using advanced teqniques like
  - model quantization, pruning, or distillation?
  - multig