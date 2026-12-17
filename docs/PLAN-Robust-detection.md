# Robust detection at hard angles + face editing (2026-12-11)
Status: Done 2026-12-11 (steps 1–6).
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
4. ✅ `FaceAge` (FRAN): age + target age, worker thread (~0.1 s/face, one-pass rewrite), difference mode.
5. ✅ `FaceEdit` (LivePortrait): FaceFusion's sliders, worker thread. Its 3-D convolutions ran on the CPU (~1.1 s/face);
   `scripts/optimize-liveportrait.py` rewrites them as 2-D ones: ~0.15 s/face, same result. Live, frames in
   between get the latest change (optical flow + detail) applied to their own pixels.
6. ✅ Presets `face-edit`, `tracking-head-pose-camera`; VR swap presets per eye + heads.
7. Later: stereo-triangulated HRFFA points for VR near tier (metric pose + distance), SegFace export,
   age estimation for FaceAge.
