# Gaussian avatars (PoCoRA / `.gvrm`)
Status: Not started (planned 2026-12-20).
Goal: draw a rigged Gaussian-splat avatar into the video, posed from a clip, the head pose or the
full body, fast enough for live use and in stereo for VR.

## What PoCoRA is
- Not a per-frame ML model: a file format plus readers ([gvrm.dev/pocora](https://gvrm.dev/pocora),
  spec `SPEC.md` in [naruya/gvrm](https://github.com/naruya/gvrm)). The avatar is made once, offline.
- `.gvrm` = glTF 2.0 binary that is also VRM 1.0, ~3 MB per 100k splats:
  - skeleton: VRM 1.0 humanoid in T-pose + helper bones (armpits, groin; each turns by a share of
    its neighbours' swing, optional for readers);
  - splats: `KHR_gaussian_splatting`, SPZ-compressed, SH degree 0–3;
  - skin: glTF skinning, 4 joints + weights per splat, inverse bind matrices;
  - normals (optional, for relighting); VRM meta (author, licence, permitted use).
- Motion: dual-quaternion skinning of each splat by its 4 joints; no mesh, no simulation.
- Coordinates: metres, +Y up, facing +Z, origin on the floor between the feet.
- Readers: three.js, Babylon, PlayCanvas, Unity, Unreal, Blender, Omniverse; no native C++.
  three.js: 925 fps for 1 avatar at 1080p on an RTX 4090.
- Avatar creation (single image or Scaniverse 3DGS scan) is their web tool; the generator source
  is not public (`github.com/naruya/PoCoRA` 404 on 2026-12-20). MANTLE only reads `.gvrm`.
- Licences: format + readers MIT (blender-gvrm GPL-3.0); sample avatars "free for any use, except
  anything offensive or harmful"; each avatar carries its own VRM licence.

## Graph
```
Camera/Video ─┬──────────────────────────────────────┐
              └─► BodyPose (new, ONNX) ──► GaussianAvatar (new, Metal) ──► composite ─► Display / VR
                  HeadPose (existing) ───┘        ▲ .gvrm
                  .vrma / FBX clip ──────┘
```

## Build order
1. **Loader:** `src/avatar/` with a `.gvrm` reader: cgltf (MIT, single file) + nianticlabs/spz
   (MIT, C++) into `contrib/`; skeleton, splats, skin weights, VRM meta. C++ unit test on a sample file.
2. **Renderer:** `GaussianAvatarModule` (`.mm`, `GpuContext`): Metal compute for skinning →
   project to 2D Gaussians → radix depth sort → tiled back-to-front blending. RGBA layer + mask;
   composite with existing code. Static T-pose first. Settings: FOV, position, scale, yaw, avatar file.
3. **Clip playback:** `.vrma` (glTF, same parser); FBX via ufbx (MIT) for Mixamo clips.
   **Benchmark here** (ms per avatar at 1080p and 4K, sort vs blend) before any tracking work.
4. **Head drive:** `HeadPose` yaw/pitch/roll into the head/neck bones, smoothed. First live demo.
5. **Stereo / VR:** two perspective passes (eye offset), then the existing `VrGpu`/`reframe360`
   mapping to fisheye/equirect SBS; no direct equirect splatting.
6. **Body pose:** `BodyPoseModule` with a 3D body model (candidates: RTMW3D, BlazePose GHUM-style;
   licence check as in FACE-SWAP-MODEL-SELECTION) → retarget to VRM bones (per-limb look-at,
   twist from hands/feet, `PointSmoother`), including helper bones.
7. **Polish:** relighting from normals, avatar occlusion by the person (segmentation mask),
   several avatars, GUI avatar picker; licence of each avatar shown with the other licence warnings.

## Presets and tests
- `presets/fx-avatar-clip.txt`, `fx-avatar-head.txt`, later `tracking-bodypose.txt` and `fx-avatar-vr.txt`.
- Test pipelines in `tests/fixtures/` on `target-1080p.mp4` + one sample `.gvrm`
  (missing file → skip with a note, like the models).

## Open questions
- Metal speed of ~100k splats at 1080p/4K on Apple Silicon (step 3 answers it).
- Will the single-image generator be released (a `AvatarCreate` module later), or only the web tool?
- Use: replace the person (needs body pose + inpainting) or add an avatar next to them (simpler)?
- Can the sample avatars live in the repo, or downloaded like the models?
