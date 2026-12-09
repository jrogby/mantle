# Model selection for a MANTLE face-swap graph (multi-face, stereo VR)

Last updated: 2026-12-10 · Target app: MANTLE (`~/repos-labs/mantle-pipeline`, C++17 + OpenCV + ONNX Runtime/CoreML on Apple silicon) · Built on: research.md (ml-models-ops `catalog/face-swap/research.md`), VR processing (ml-models-ops `catalog/face-swap/vr-processing.md`), extreme pose & occlusion (ml-models-ops `catalog/face-swap/extreme-pose-occlusion.md`), [VR-MODULES-PLAN.md](VR-MODULES-PLAN.md)

Copy of ml-models-ops `catalog/face-swap/mantle-model-selection.md` (2026-12-10); that catalog is the source, update it there first.

> ⚠️ **Not web-verified:** model facts come from the catalog docs linked above (same caveats apply). Timings marked *est.* are estimates for an M3 Max, not measurements. The stereo numbers in §4 are computed, not measured. Benchmark before committing.

> **Goal:** a robust, fast swapper that handles hard angles and swaps **at least two people at once**, each to their own source identity, on SBS VR footage. That means **≥ 4 swaps per frame** (2 people × 2 eyes). Everything below scales to N people.

---

## 1. TL;DR picks

| Graph node            | Live preview (≥ 15 fps)                          | Export quality (frame-exact)                                            | Already in MANTLE?                       |
|-----------------------|--------------------------------------------------|-------------------------------------------------------------------------|------------------------------------------|
| Coarse detect (ERP)   | YuNet or SCRFD-2.5G @ 320 on a downscaled eye    | SCRFD-10G-KPS @ 640 on perspective tiles                                | YuNet, SCRFD 160/640 (320 fails to load) |
| Fine detect / align   | Detector 5 kps on the crop atlas                 | 5 kps + 2d106det / HRFFA refinement                                     | 5 kps yes                                |
| Head pose / gating    | 6DRepNet360                                      | 6DRepNet360 + stereo-triangulated landmarks                             | no                                       |
| ID routing (who→whom) | Small recognizer (buffalo_s MBF / EdgeFace-XS)   | Same, plus w600k_r50 confirmation                                       | w600k_r50 only                           |
| Swapper               | inswapper_128 fp16 → **HyperSwap 1a/1c 256**     | **AlphaFace 256** (hard angles) / HyperSwap 1b / SimSwap 512 (near POV) | inswapper_128, moderno_core v1.1         |
| Mask                  | occluder + BiSeNet-18 parsing, EMA               | XSeg ∩ occluder ∩ parsing, EdgeTAM/SAM 2.1 for props, MatAnyone hair    | occluder                                 |
| Restore               | none, or GPEN-256 on near faces only (blend 0.5) | CodeFormer w≈0.7 / GPEN-512 + stereo detail transfer, or DicFace/KEEP   | GPEN-256, GFPGAN 1.4, CodeFormer         |
| Reprojection          | `VRProject` core, coarse LUT                     | same, cubic interp in export mode                                       | planned (VR plan phase 0–1)              |

The three biggest wins, in order:
1. **One crop atlas per frame** (§3): unwarp every face from both eyes into one rectified image, so the existing face modules process all crops in one pass.
2. **Stereo-aware work sharing** (§4): one identity, one pose gate, one colour transfer per *stereo track*; swap far faces in one eye only and transfer.
3. **Size-routed swappers** (§5.4): 128 px model for small faces, 256 for mid, 512 for near POV faces. Don't pay 256/512 cost on a 70 px face.

---

## 2. Constraints that drive the choices

| Constraint                                                                                                | Consequence for model choice                                                                                                                                                                           |
|-----------------------------------------------------------------------------------------------------------|--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| Runtime is ONNX Runtime + CoreML EP (`OnnxModel`: `coreml`, `coreml_gpu`, `coreml_ane`, `coreml_fp16`, …) | Prefer ONNX models with **static shapes** and fp16-safe ops. PyTorch-only models (CSCS `.pth` variants, DreamID-V, CanonSwap) are offline-only unless converted.                                       |
| Swap cost today: inswapper ~25 ms/face, GPEN-256 ~43 ms/face (MANTLE sidecars)                            | 4 crops × (25 + 43) ≈ 270 ms/frame unbatched. Restoration, not swapping, is the bigger cost.                                                                                                           |
| 8K VR180 SBS ≈ 22.8 px/° per eye                                                                          | Face width: ~520 px at 0.4 m, ~210 px at 1 m, ~105 px at 2 m, ~70 px at 3 m (see VR processing (ml-models-ops `catalog/face-swap/vr-processing.md`)). A single swapper resolution can't fit all of these well.                          |
| Stereo viewing                                                                                            | L/R differences in identity, texture, mask edge, colour or on/off state cause binocular rivalry, which is more visible than 2D flicker. Every per-face decision must be made **once per stereo pair**. |
| Hard angles (POV from below, profiles, close occluders)                                                   | Need pose-robust swapper + pose gating + per-eye occluder masks (a hand at 20 cm occludes different parts of the face in each eye).                                                                    |
| Licence                                                                                                   | Almost every swapper and recognizer here is non-commercial or unclear (see research.md (ml-models-ops `catalog/face-swap/research.md`)). Fine for personal use; flag for anything distributed.                                          |

---

## 3. Recommended graph

```text
VideoHW (VideoToolbox, NV12/BGRA)
   │ frame
   ├──► FaceDetector [coarse]  ── low-res ERP per eye, or 6–8 perspective tiles per eye, every N frames + tracking
   │          │ faces (per eye, track IDs, 5 kps)
   │          ▼
   │     StereoPair  ── NEW: match L↔R tracks → one stereo track; disparity d; depth Z; tier (§4.2);
   │          │          identity routing (target track → source identity), hysteresis
   │          ▼
   ├──► VRFaceUnwarp  ── planned: per stereo track, render L and R crops with the SAME rotation
   │          │          (rectified pair, off-axis shift to centre each eye) into ONE atlas image
   │          │ atlas + faces (one per crop, carries stereo-track id + eye)
   │          ▼
   │     FaceDetector [fine] ── on the atlas: 5 kps (+106 pts) in rectilinear space
   │          ▼
   │     HeadPose ── NEW: 6DRepNet360 per crop → yaw/pitch/roll; gate decided per stereo track
   │          ▼
   │     FaceMask ── occluder ∩ parsing per crop (occluders per eye, never transferred)
   │          ▼
   │     FaceSwap ── identity_map routing, batch = crops in atlas, size-routed model (§5.4)
   │          ▼
   │     FaceRestore ── near tier only; deterministic; blend ≤ 0.6 in VR
   │          ▼
   │     StereoHarmonize ── NEW: shared colour transfer, mask feather, detail transfer, temporal EMA
   │          ▼
   └──► VRFaceRewarp ── inverse remap with valid mask, distance-transform feather, paste into ERP
              ▼
         VideoWriter (HEVC/ProRes, vr_meta)
```

Why an atlas: MANTLE's `FaceSwap`, `FaceMask` and `FaceRestore` already take *frame + faces*. If `VRFaceUnwarp` emits an atlas (e.g. a 2-column grid: row = stereo track, column = L | R, each cell 512²) plus a face list in atlas coordinates, those modules run unchanged on VR, handle any number of people, and see all crops of a frame together (natural batching, both eyes always processed on the same frame). `VRFaceRewarp` uses the cell → (eye, rotation, FOV) table to map results back.

Cell size: pick per frame from the largest face, clamp to 256–768. Sample at native density (no upsampling in the unwarp); the swapper does its own resize to its input size.

### 3.1 Raw SBS swap vs unwarped crops

Swapping directly on the raw SBS frame often works, and fails mainly for **near faces**. The reasons:

| Cause                                                                                                                                      | When it bites                                                        | Fixed by unwarping?                                                                                                                            |
|--------------------------------------------------------------------------------------------------------------------------------------------|----------------------------------------------------------------------|------------------------------------------------------------------------------------------------------------------------------------------------|
| ERP horizontal stretch 1/cos λ (λ = latitude)                                                                                              | Faces away from the horizon                                          | Partly by the alignment, fully by unwarping                                                                                                    |
| **Stretch varies across the face**: forehead and chin sit at different latitudes; the difference ≈ tan\|λ\| · Δλ (Δλ = face height in rad) | Large faces off the horizon, i.e. near POV subjects below the camera | **Yes**. A 5-point similarity alignment (rotation + uniform scale + shift) can't remove a non-uniform stretch                                  |
| Paste-back mismatch: the swap output is straight in aligned space, the surroundings are curved in ERP                                      | Same as above                                                        | **Yes**; shows as jaw/hairline drifting at the mask edge                                                                                       |
| Worse 5 kps on stretched faces                                                                                                             | Same as above                                                        | Yes, if landmarks are refined on the unwarped crop                                                                                             |
| Fisheye: anisotropy θ/sin θ grows with the off-axis angle θ (~1.2 at 60°, ~1.4 at 80°)                                                     | Raw fisheye SBS, faces towards the image-circle edge                 | Yes                                                                                                                                            |
| **Real perspective** at close range (at 0.4 m the nose is ~25% closer than the ears)                                                       | Any face < ~0.6 m                                                    | **No.** A centred rectilinear view keeps it. Needs a pose-robust swapper (AlphaFace) or 3D-aware methods (CanonSwap, 3DMM frontalize, offline) |
| Resolution: a 520 px face fed to a 128/256 model                                                                                           | Near faces                                                           | No; see size routing (§5.4)                                                                                                                    |

How much the stretch varies across the face (relative difference in horizontal scale between forehead and chin, computed for 8K VR180):

| Face              | λ = 0° | λ = −20° | λ = −40° |
|-------------------|--------|----------|----------|
| 0.4 m (~23° tall) | ~1%    | 15%      | **34%**  |
| 1 m (~9°)         | < 1%   | 6%       | 13%      |
| 2 m (~4.6°)       | < 1%   | 3%       | 7%       |

(At λ = 0 only the small ERP-vs-rectilinear difference φ²/3 remains: ~1.3% at the edge of a 23° face.)

**Recommendation: fold the projection into the alignment warp.** The swapper already resamples twice: once to align the face to its template (`warpAffine`), and once to paste the result back (inverse `warpAffine`). Replace both with remaps that include the projection:

- **In:** template pixel → inverse similarity → tangent plane at the face centre (rotated by the face roll) → ray → ERP/fisheye pixel.
- **Out:** for ERP pixels in the face's bounding box: ERP → ray → tangent plane → similarity → template pixel. Use the same valid mask and feather as the swap mask.
- **Landmarks:** detect coarse on the raw frame, map the 5 kps through `fromRay`/`toRay` into the tangent plane, fit the similarity there. Better: re-detect the kps on the unwarped crop (two-pass).

This adds **no extra resampling pass** (no extra blur compared with the raw path) and costs one 256–512² remap per face per direction, well under 1 ms. So unwarping can be always on; keep the raw path only as a fallback when the lens/projection is unknown.

How this fits the atlas in §3:

1. **Phase 1, atlas:** keeps the face modules unchanged, at the cost of one extra resampling pass (ERP → atlas cell). Supersample the cells 1.5–2× relative to the face's native density so that pass stays invisible.
2. **Phase 2, folded warp:** each face record carries its crop geometry (projection spec, eye, tangent-plane rotation, FOV). `FaceFxBase` builds the combined remap for alignment and paste-back directly on the ERP frame, so the atlas resample goes away. The atlas can stay as a debug/preview output.

If you keep a per-face switch instead of always unwarping: unwarp when tan|λ| · Δλ > ~0.05–0.08 for ERP, or when the face centre is beyond ~50–60% of the image-circle radius for fisheye. In practice that means "near and off the horizon". Decide per stereo track (both eyes the same way), with hysteresis.

---

## 4. Stereo optimizations (SBS)

### 4.1 Things to share per stereo track (cheap, always do)

| Shared item                                            | Why                                                                                                           |
|--------------------------------------------------------|---------------------------------------------------------------------------------------------------------------|
| Source identity latent                                 | Already one per identity in `FaceSwap`. Never re-pick per eye.                                                |
| Identity routing decision                              | Run the routing recognizer on the better eye only; both eyes inherit it. Recheck every ~1 s, with hysteresis. |
| Pose gate (swap on / fade / off)                       | Average yaw from both eyes. An "on in one eye, off in the other" frame is the worst artefact in VR.           |
| Colour/lighting transfer stats                         | Estimate once (on the hero eye, or the union of both crops), apply the same transform to both.                |
| Feather width, mask EMA state, blend, restore strength | Identical parameters keep the seam in the same place for both eyes.                                           |
| Temporal smoothing of crop pose (yaw/pitch/roll/FOV)   | Smooth the stereo track, then derive each eye's crop from it.                                                 |

### 4.2 Distance tiers: swap both eyes, or one and transfer?

The two eyes see a face from angles that differ by about B/Z (B ≈ 60–64 mm): **9° at 0.4 m, 3.7° at 1 m, 1.8° at 2 m, 1.2° at 3 m.** For far faces the second swap is almost redundant. The deciding quantity is how much parallax there is *inside* the face, because a 2D shift can't reproduce it:

```
within-face parallax  Δd ≈ d² · ΔZ / (f · B)
  d  = measured L/R disparity of the face centre (px)   ← StereoPair measures this, no depth model needed
  ΔZ ≈ 0.10 m (nose tip to cheek/ear relief)
  f  = focal length in px of the native-density crop ≈ (px per degree) × 57.3
  B  = camera baseline (from the lens profile)
```

8K VR180 (f ≈ 1300 px, B = 64 mm): Δd ≤ 1 px when **d ≤ ~29 px (Z ≳ 3 m)**. 5.7K (f ≈ 920 px): d ≤ ~24 px (Z ≳ 2.4 m). (Assumes parallel cameras, zero disparity at infinity; if the footage has a convergence shift, subtract it first.)

| Tier     | 8K condition           | Face size  | Strategy                                                                                                                                                                  | Swaps |
|----------|------------------------|------------|---------------------------------------------------------------------------------------------------------------------------------------------------------------------------|-------|
| **Near** | d > ~55 px (Z < 1.5 m) | 140–520 px | Swap **both eyes** with the 256/512 swapper. Masks per eye. Restore both, with stereo detail transfer (§4.4).                                                             | 2     |
| **Mid**  | d ≈ 29–55 px (1.5–3 m) | 70–140 px  | Default: swap both eyes (256 model). Experimental: hero-eye swap + **landmark mesh warp** to the other eye (106-pt correspondences from both eyes capture nose parallax). | 2 (1) |
| **Far**  | d < ~29 px (Z > 3 m)   | < 70 px    | Swap the **hero eye only** with the 128 model, shift by d (sub-pixel) into the other eye. No restore.                                                                     | 1     |

Hero eye = the eye where the face is larger, more frontal and less occluded (score from detector confidence × visible-mask area × cos(yaw)).

Transfer safety check: warp the hero eye's *occluder mask* to the other eye and compare it with the occluder mask computed there. If IoU < ~0.9 (something close is occluding one eye differently), fall back to per-eye swap for that frame (with hysteresis).

Typical saving in a 2-person POV scene (one near, one far): 3 swaps instead of 4, and 2 restores instead of 4.

### 4.3 Rectified crops make L/R work trivial

Render both eyes' crops with the **same rotation R** (from the stereo track's smoothed direction) and the same FOV, and centre each eye's face by shifting the principal point (an off-axis crop) instead of rotating. Then the two crops form a rectified stereo pair: corresponding points lie on the same row, offset by disparity only. This gives you:

- **Correspondence for free:** detect in one eye, find the other with a 1D NCC search along the row (sub-ms). Still run the fine detector on both every few frames to catch asymmetric occlusion.
- **Mask/detail transfer** as a horizontal shift (far tier) or a 1D-disparity mesh warp (mid/near).
- **Stereo head pose:** triangulate matching landmarks from both eyes to get metric 3D landmarks → head pose and depth without a monocular pose model. Most useful at extreme yaw, where monocular estimators are weakest, but only where landmarks are reliable in both eyes.
- **Roll correction:** set the virtual camera's roll to the face roll so the swapper always sees an upright face. This replaces rotate-and-retry for VR crops.

### 4.4 Restoration is the main rivalry source

GAN/codebook restorers hallucinate high-frequency detail (pores, lashes, hair strands). They are deterministic, but slightly different inputs (two viewpoints) give different hallucinations, which shimmer in stereo. Options, cheapest first:

1. Lower blend in VR (0.4–0.6) and restore only the near tier.
2. **Detail transfer:** restore the hero eye only, take `detail = restored − unrestored` (high-pass), warp it to the other eye with the landmark mesh, add it there. One restore per stereo track, consistent texture. *(Experimental; mesh warp breaks on self-occlusion at large yaw, so fade to per-eye restore above ~45° yaw.)*
3. Temporal restorers (DicFace/KEEP) help flicker over time but not L/R consistency; still pair them with (1) or (2).

### 4.5 Scheduling on Apple silicon

- **Batch per atlas.** Export fixed-batch variants of the swapper (batch 1/2/4) — CoreML prefers static shapes — and run all swaps of a frame in one call. Gain is unmeasured; dispatch overhead is significant for 25 ms models, so expect something. *(Benchmark.)*
- **Split compute units by person, not by eye.** With `use_thread`, two `FaceSwap` instances can run in parallel, one on `coreml_gpu`, one on `coreml_ane`. Put person A on GPU and person B on ANE. Never split one person's L and R across units: ANE fp16 vs GPU numerics differ slightly, and that difference appears as an L/R mismatch.
- **Keep `interval = 1` in export.** Swapping every Nth frame lags on moving faces; in VR both eyes must always be fresh together (the atlas guarantees the "together" part).
- In export mode, throughput is the slowest module, not the sum: aim for each module < 33 ms at 30 fps. Swap (4 crops) and restore are the two that won't fit without §4.2 and §5.4.

---

## 5. Model choices per node

### 5.1 Detection and tracking

| Model                            | Use                                                                       | Notes                                                                                                                                                |
|----------------------------------|---------------------------------------------------------------------------|------------------------------------------------------------------------------------------------------------------------------------------------------|
| **YuNet 2023mar** (on disk, MIT) | Live coarse detect                                                        | Cheapest; weaker on profiles. Commercial-safe.                                                                                                       |
| **SCRFD-2.5G-KPS** @ 320/640     | Live coarse detect                                                        | Better recall than YuNet. ⚠️ The on-disk `scrfd_320` fails in ORT 1.32 (sidecar note); use 160/640 or re-export.                                     |
| **SCRFD-10G-KPS** @ 640          | Export                                                                    | Run on perspective tiles, not raw ERP: ERP stretches faces off the horizon.                                                                          |
| RetinaFace-R50                   | Export, second opinion on misses                                          |                                                                                                                                                      |
| RTMW / RTMPose (ONNX)            | Fallback head box when the face detector misses a profile or back-of-head | Ear/nose keypoints survive 90° yaw.                                                                                                                  |
| ByteTrack / OC-SORT              | Tracking (no model)                                                       | `FaceDetector` already has track IDs + One-Euro landmark smoothing; add OC-SORT-style recovery after occlusion. Cap prediction at ~0.5 s, then fade. |

### 5.2 Landmarks and head pose

| Model                  | Use                                             | Notes                                                                                                                   |
|------------------------|-------------------------------------------------|-------------------------------------------------------------------------------------------------------------------------|
| Detector 5 kps         | Swap alignment                                  | All inswapper-family swappers align with the `arcface_128` template from 5 points.                                      |
| **2d106det**           | Mask shaping, mesh warp for stereo transfer     | 5 MB. Non-commercial (InsightFace).                                                                                     |
| **HRFFA hg0/vitt-256** | Profiles where 2d106det fails                   | ONNX, 5–12 ms CPU per catalog.                                                                                          |
| MediaPipe 478          | Commercial-safe alternative; eye/mouth contours | Apache-2.0. MANTLE already uses MediaPipe iris.                                                                         |
| **6DRepNet360**        | Pose gating                                     | Tiny, full 360° yaw, ONNX-friendly. Gate: full swap < 55°, ramp to original 55–80°, off > 80° (tune per swapper, §5.4). |
| 3DDFA-V3 / SMIRK       | Export only: dense 3D fit for extreme pitch/yaw | PyTorch; ONNX export unverified.                                                                                        |

### 5.3 Recognizers

| Model                                             | Use                                                                      | Notes                                                                                            |
|---------------------------------------------------|--------------------------------------------------------------------------|--------------------------------------------------------------------------------------------------|
| **w600k_r50** (on disk)                           | Source latent for inswapper-family, HyperSwap, AlphaFace, InStyleSwapper | Once per source identity, not per frame.                                                         |
| buffalo_s MBF / EdgeFace-XS / LVFace-T            | **Identity routing**: which tracked person gets which source             | Small, per track at birth + ~1 s recheck. Compare against a reference gallery per target person. |
| LVFace-B / AdaFace                                | QA only: measure ID similarity of the result                             | Independent of the swapper's training recognizer, so scores aren't biased.                       |
| CSCS ArcFace (R100) + ID adapter, SimSwap ArcFace | Only if you use those swappers                                           | Each swapper needs the recognizer it was trained with.                                           |

Routing for ≥ 2 people: today `FaceSwap.source` is `image | capture | swap_people | input`. Add an `identity_map` mode: a list of `(target reference image(s) → source image)` pairs. `StereoPair` matches each stereo track against the target references (cosine, hysteresis, Hungarian assignment so two tracks never take the same target) and writes the chosen source id into the face record. `FaceSwap` then looks up the precomputed latent per face.

### 5.4 Swapper matrix

| Swapper                                     | Res            | Source embedding                             | Hard-angle robustness                      | MANTLE effort                                                                                       | *est.* ms/face (M3 Max)          | Licence                                                              |
|---------------------------------------------|----------------|----------------------------------------------|--------------------------------------------|-----------------------------------------------------------------------------------------------------|----------------------------------|----------------------------------------------------------------------|
| **inswapper_128 fp16** (on disk)            | 128            | w600k × emap, normalised                     | Weak > 60° yaw                             | Works now                                                                                           | ~25 (measured, sidecar)          | Non-commercial                                                       |
| moderno_core v1.1 (on disk)                 | 128            | inswapper format                             | ?                                          | Works now                                                                                           | ~25 (sidecar)                    | ? — origin not in catalog; document it in research.md (ml-models-ops `catalog/face-swap/research.md`) |
| InStyleSwapper256 A/B/C                     | 256            | inswapper format (w600k × emap)              | Medium                                     | Small: 256 template + crop size                                                                     | ~40–60                           | Unclear → treat NC                                                   |
| **HyperSwap 1a / 1b / 1c**                  | 256            | **plain normalised** w600k (no emap)         | Medium-good                                | Small: new embedding mode, 256, check normalisation and outputs against FaceFusion's model registry | ~40–60                           | ResearchRAIL                                                         |
| **AlphaFace 256** (ONNX via FaceFusion 3.9) | 256            | w600k, 112 source crop                       | **Best real-time option for extreme pose** | Medium: verify I/O, CoreML coverage of the graph                                                    | 40–80 (local MPS guide, PyTorch) | Code MIT, model NC                                                   |
| CSCS 256                                    | 256            | own R100 ArcFace + ID adapter (2 embeddings) | Good at hard angles, strong likeness       | Medium: two extra models                                                                            | ~60–100                          | Academic NC                                                          |
| SimSwap 512 (unofficial)                    | 512            | own ArcFace                                  | Medium                                     | Medium                                                                                              | ~100+                            | CC BY-NC                                                             |
| GHOST 1/2/3                                 | 256            | own ArcFace                                  | Medium                                     | Medium; large ONNX (0.5–0.8 GB)                                                                     | ~60–100                          | Apache-2.0 (only clean option)                                       |
| ReSwapper 256                               | 256            | inswapper format                             | Medium                                     | Small                                                                                               | ~40–60                           | AGPL ⚠️                                                              |
| DreamID-V, CanonSwap                        | 480–720P video | —                                            | Best (canonical space / video diffusion)   | Not in-graph: offline batch on unwarped per-track crop videos                                       | seconds/frame                    | Mixed / RAIL                                                         |

**Recommendation:**

1. **Now:** keep inswapper_128 as the far-tier and fallback model.
2. **Next:** add **HyperSwap 1a** (stable) as the default mid/near swapper; add **AlphaFace 256** and let the pose gate switch to it above ~40° yaw (switch per stereo track with a crossfade over ~6 frames, never per eye). If AlphaFace benchmarks fast enough on CoreML, make it the default and drop the switch.
3. **Near POV hero faces (export):** compare HyperSwap 1b + restorer vs SimSwap 512 native. At 400–520 px faces, a 256 output is upscaled 2×; native 512 may beat "256 + restorer" and avoids restorer rivalry.
4. **Size routing** in the graph: two or three `FaceSwap` instances with `min_face`/`max_face` filters (add `max_face`), e.g. < 90 px → inswapper_128, 90–300 px → HyperSwap/AlphaFace 256, > 300 px → 512 path. Route by the stereo track's size so both eyes always use the same model.
5. **Offline hero shots:** treat DreamID-V/CanonSwap as a separate batch tool on the hero eye's unwarped crop video, then use §4.2 mesh-warp transfer. Running diffusion per eye gives inconsistent eyes even with a shared seed.

Per-model sidecar fields to add (fits MANTLE PLAN 3.1, "settings tied to the model"):

```json
{
  "title": "HyperSwap 1a 256",
  "model": {
    "kind": "swap",
    "input_size": 256,
    "template": "arcface_128",
    "normalize": "?",
    "color_order": "rgb",
    "embedding": "normalized",
    "recognizer": "face_recognizer_arcface_w600k_r50.onnx",
    "batch_sizes": [1, 2, 4]
  },
  "defaults": { "blend": 1.0, "feather": 0.1, "interval": 1, "max_yaw": 60 }
}
```

`embedding`: `emap` (inswapper family: latent = normalise(emb · emap)), `normalized` (HyperSwap), `own` (model ships its recognizer). Fill `normalize` from FaceFusion's registry when converting; it differs per model.

### 5.5 Masks and compositing

| Model                            | Use                                       | Notes                                                                                                                                                       |
|----------------------------------|-------------------------------------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------|
| **occluder.onnx** (on disk, 256) | Per-crop occluder mask                    | Run **per eye**: near occluders differ between eyes.                                                                                                        |
| BiSeNet-18/34 parsing            | Face region, mouth/eyes, glasses class    | Intersect with occluder: `mask = parsing ∩ (1 − occluder) ∩ valid`. The *face-region* part can be shared/transferred between eyes; the occluder part can't. |
| XSeg (FF xseg 1/2/3, ReHiFace)   | Export: min-combine several               | GPL-3.0. Train on your own failure frames for recurring props.                                                                                              |
| **EdgeTAM** (CoreML) / SAM 2.1   | Persistent occluders (hand, mic, glasses) | Seed from XSeg, propagate; re-seed periodically. Apache-2.0.                                                                                                |
| RVM / MODNet                     | Live hair alpha (low res, crop only)      |                                                                                                                                                             |
| MatAnyone                        | Export hair/thin-structure alpha          | NC.                                                                                                                                                         |

Compositing in `VRFaceRewarp`: inverse remap result + mask with the same LUT, valid-pixel mask, **distance-transform feather** (VRSwap's 1–2 px Sobel feather is too thin), paste occluders back on top: `out = orig · occ + swapped · (1 − occ)`.

### 5.6 Restoration and upscaling

| Model                          | Use                             | Notes                                                                                                             |
|--------------------------------|---------------------------------|-------------------------------------------------------------------------------------------------------------------|
| **GPEN-BFR-256** (on disk)     | Live, near tier only            | ~43 ms/face (sidecar).                                                                                            |
| GFPGAN 1.4 (on disk)           | Commercial-safe restore         | Apache-2.0.                                                                                                       |
| **CodeFormer** w≈0.7 (on disk) | Export, best identity retention | NC weights.                                                                                                       |
| GPEN-512 / RestoreFormer++     | Export, near POV faces          | Pair with §4.4 detail transfer.                                                                                   |
| DicFace / KEEP                 | Export, temporally stable       | NC; doesn't fix L/R consistency on its own.                                                                       |
| Super-resolution               | **Avoid** on the full 8K frame  | Faces are pasted back at native density; SR only on a crop if the swapper output is smaller than the target face. |

---

## 6. Handling demanding angles, mapped to nodes

| Case                                  | Node(s)                  | Action                                                                                                                                                                                                      |
|---------------------------------------|--------------------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| Profile (yaw > 60°)                   | HeadPose, FaceSwap       | Switch to AlphaFace above ~40°; ramp blend to original 55–80°; gate per stereo track.                                                                                                                       |
| POV from below / large pitch          | VRFaceUnwarp, landmarks  | Centre the virtual camera on the face (removes the ERP stretch that varies across the face, §3.1); 106/HRFFA landmarks; parsing-based chin mask. Close-range perspective (big nose) remains: use AlphaFace. |
| Roll / upside-down                    | VRFaceUnwarp             | Virtual camera roll = face roll. Outside VR: rotate-and-retry only on a miss (MANTLE PLAN 1.2).                                                                                                             |
| Face cut by image-circle / frame edge | VRFaceUnwarp, Rewarp     | Track the valid-pixel mask through both warps; zero the blend outside it.                                                                                                                                   |
| Hands / objects at close range        | FaceMask                 | Per-eye occluder + EdgeTAM; transfer-check (§4.2) forces per-eye swap.                                                                                                                                      |
| Detector loses the face               | FaceDetector, StereoPair | Tracker prediction ≤ 0.5 s, use the other eye's detection + disparity, RTMW head box, then fade out.                                                                                                        |
| Two people overlapping                | StereoPair, FaceMask     | Hungarian assignment for routing; the front face's mask is an occluder for the back face.                                                                                                                   |

---

## 7. Cost budget (2 people × 2 eyes, 8K VR180, M3 Max, *est.*)

| Step                                       | Naive                  | With §4 + §5.4 (one near, one far person)                       |
|--------------------------------------------|------------------------|-----------------------------------------------------------------|
| Decode 8K HEVC (AVAssetReader → NV12)      | ~5 ms                  | ~5 ms                                                           |
| Coarse detect (every 3rd frame + tracking) | ~10 ms                 | ~4 ms (one eye + row search)                                    |
| Unwarp to atlas (coarse LUT, CPU)          | ~5 ms                  | ~5 ms                                                           |
| Fine detect + 6DRepNet360 on atlas         | ~8 ms                  | ~8 ms                                                           |
| Masks (occluder + parsing, 4 crops)        | ~20 ms                 | ~15 ms (3 crops)                                                |
| Swap                                       | 4 × 25–60 = 100–240 ms | 2 × 50 + 1 × 25 ≈ 125 ms → split GPU/ANE by person ≈ 75 ms wall |
| Restore                                    | 4 × 43 = 172 ms        | 1 × 43 + detail transfer ≈ 50 ms                                |
| Harmonise + rewarp + paste                 | ~10 ms                 | ~10 ms                                                          |

Export pipelines modules across frames, so the limit is the slowest module (swap). Expect roughly 10–15 fps export with these optimisations vs ~4 fps naive. Live 8K is out of reach; live preview at 4K SBS with inswapper/HyperSwap and no restore should approach 15–20 fps.

---

## 8. How to evaluate candidates

Test set: own SBS clips with two people at 0.4 / 1 / 2 / 4 m, yaw sweeps to 90°, looking up/down, hand-over-face, glasses.

| Metric                 | How                                                                                                                                                      | Pass                                                                  |
|------------------------|----------------------------------------------------------------------------------------------------------------------------------------------------------|-----------------------------------------------------------------------|
| Identity               | Cosine sim (LVFace-B, *not* w600k) between result and source, binned by yaw 0–30 / 30–60 / 60–90°                                                        | Per bin, compare swappers; use the bins to set the switch/gate angles |
| **Stereo consistency** | Warp R result to L by disparity, mean abs diff in the face mask, **minus** the same for the original frames (excess inconsistency added by the pipeline) | Near zero; view in a headset to confirm                               |
| Temporal               | Flow-warped frame-to-frame diff in the face mask, result minus original                                                                                  | No visible flicker in headset                                         |
| Gate correctness       | Frames where one eye is swapped and the other isn't                                                                                                      | 0                                                                     |
| Speed                  | `/pipeline/stats` per-module ms, export fps                                                                                                              | Budget in §7                                                          |

---

## 9. Build order in MANTLE

1. `src/vr/` projection core + `VRFaceUnwarp`/`VRFaceRewarp` emitting an **atlas** (VR plan phase 0 and 3).
2. `StereoPair`: L↔R matching, disparity, tiers, identity routing (`identity_map`).
3. `HeadPose` (6DRepNet360) + per-stereo-track gate with hysteresis.
4. `FaceSwap`: sidecar `embedding`/`input_size`/`batch_sizes`; HyperSwap and AlphaFace presets; `max_face` for size routing.
5. `StereoHarmonize`: shared colour transfer, mask EMA, far-tier transfer, then (experimental) mesh-warp and detail transfer.
6. Benchmark per §8; then decide AlphaFace-as-default and the 512 near path.
7. Fold the projection into the alignment/paste-back warp in `FaceFxBase` (§3.1 phase 2) and retire the atlas resample.

## Open questions

1. Is "two faces" two *people* (assumed here), or one person seen by two eyes? If the latter, drop identity routing and size routing to one track; §4 still applies.
2. Target footage: which lenses/resolutions (5.7K vs 8K changes the tier thresholds), and is the near-POV distance (< 0.5 m) the common case?
3. Personal use only, or distributed? If distributed, only GHOST + YuNet/MediaPipe + GFPGAN are near-clean, and the recognizer still needs a licence.
