# Changelog

Short notes on what changed; details in git history and `docs/PLAN-*.md`.

## 2026-12-17
- HDR: Video detects HDR10/PQ, HLG and Dolby Vision; `hdr` = sdr (macOS tone map) / keep (10-bit) / raw.
- ToneMap module: HDR → SDR on the GPU, exposure in f-stops, auto exposure + compensation,
  BT.2390 / Hable / ACES / AgX / Reinhard / Mobius, presets. Presets basic-hdr-tone-map, record-hdr-to-sdr.
- 10-bit (x420) frames in Frame, ProxyComposite and the VR kernels; `scripts/make-hdr-clips.py`.
- `feature/vr-face-swap` merged into main; plan split into short entries + `docs/PLAN-*.md`.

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
