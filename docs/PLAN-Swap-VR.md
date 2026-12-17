# VR face swap (branch `feature/vr-face-swap`)
Status: Paused. Step 1 done (2026-12-10); steps 2–7 open. Merged to main 2026-12-17.
Goal: a robust, fast swapper for hard angles that swaps at least two people at once, each to
their own source identity, on SBS VR footage (≥ 4 swaps per frame).

- Model choices and graph: [../docs/FACE-SWAP-MODEL-SELECTION.md](../docs/FACE-SWAP-MODEL-SELECTION.md)
  (copy of ml-models-ops `catalog/face-swap/mantle-model-selection.md`).
- Projection core and VR modules: [../docs/VR-MODULES-PLAN.md](../docs/VR-MODULES-PLAN.md).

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
- `VRFaceUnwarp` (GPU, ~0.6 ms) → face modules on the atlas → `VRFaceRewarp` (GPU, ~1.5 ms at 4320x2160). Preset `../presets/swap-vr.txt`.
- Measured, fisheye 4320x2160 @ 50 fps: detect + unwarp + fine detect + mask keep 50 fps; swap ~36 ms and GPEN restore ~40 ms per frame (both eyes) → ~14 fps. Next speed win: one model call for both eyes (batch 2), or hero-eye restore + detail transfer.
- Fisheye FOV from stereo is low/medium confidence (~222° on the test clip); equirect is reliable.

Scope (answered 2026-12-10): one person seen by both eyes first; 1440p–2160p SBS common, up to 5.7K; non-commercial, warn about licences.

Open questions (model selection, end): two people or one person × two eyes; target lenses and
resolutions; personal use or distributed (licences).

Findings from the 2D test runs (input for a settings helper later):
- GPEN-256 on `coreml_gpu`: least flicker, fastest restore. Landmark smoothing 0.5 removed eye flicker/ghosting.
- Without restore, inswapper_128 output is too blurry on a 720p face.
- Swap seams on cheeks: fixed with `color_match`. Some flicker/ghosting remains on the hard clip.
