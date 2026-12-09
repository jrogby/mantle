# VR modules for MANTLE: research summary and plan

Sources: everything under `ai-vr-tooling/` (notes, bookmarks, local repos, zips), the web pages those bookmarks point to (FFmpeg `vf_v360.c`, Paul Bourke, vr180-convert, spatial-media, Apple's APMP docs), and the MANTLE source in `~/repos-labs/mantle-pipeline`.

Main goal: **fast conversion between VR projections**, above all SBS stereo from cameras with different lenses and FOV, plus conversion to and from flat (2D) video.

---

## 1. TL;DR

- **One core is enough.** Every conversion (fisheye SBS → VR180, VR180 → flat, flat → VR screen, EAC → equirect, 190° → 180°) is the same operation: for each output pixel, build a 3D ray, rotate it, and project it into the input. Build that once as a `vr::Projection` library with a LUT cache, and the modules become thin wrappers.
- **Convert any format to any other in one pass.** Never go through an intermediate equirect. For example, Canon dual fisheye → flat 2D is a single remap. ffmpeg `v360` already works this way and is the reference design.
- **Use ffmpeg `v360` as the test oracle, not as the runtime.** It has no ARM SIMD (it runs plain C on Apple silicon), no per-eye parameters, and no lens center, radius or polynomial. Every parameter change rebuilds the whole LUT, and it has a half-pixel scale bug. A native module can beat it on every one of these points.
- **Speed comes in tiers:**
  1. CPU `cv::remap` with cached fixed-point maps (CV_16SC2). This is enough for 4K and probably 6K in real time.
  2. A Metal compute kernel that computes the rays on the fly (no LUT, hardware bilinear sampling).
  3. A fully GPU-resident path: VideoToolbox decode → Metal → VideoToolbox encode, with no BGR `cv::Mat` round trip. This is needed for 8K SBS (8192×4096 BGR = 100 MB per frame).
- **The MANTLE framework has two bottlenecks to fix first.** Decoding goes through `cv::VideoCapture` (CPU, converted to BGR), and `ImageFilterModule` clones every input frame and assumes the output is the same size as the input.
- **Fits the existing modules well.** Unwarp the area around a face to perspective, run the existing FaceSwap/FaceRestore on it, and warp it back (the VRSwap approach). This makes MANTLE's face modules work on VR footage.

---

## 2. Inventory of `ai-vr-tooling/`

| Folder                         | What's there                                                                                                                                                                                                                                                                                                                                                               | Relevance                                                   |
|--------------------------------|----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|-------------------------------------------------------------|
| `ffmpeg/`                      | Bookmarks: v360 docs and source, EAC→equirect, fisheye de-warp, VR180→2D, adding 3D metadata, crop/pad. Notes: `vrtool-commands.txt`, `ffmpeg video render.txt`                                                                                                                                                                                                            | **High.** Reference implementation and recipes              |
| `vr-convert&edit/`             | `vr-resolutions.md` (resolution and camera table), `vr_formats_v0/v1.txt` (player filename tags), Lenovo Mirage flatten script, Quest max-resolution clipping, fishconLC (Xojo fisheye GUI), Reframe360 OFX zips, 360 Metadata Tool, Insta360 LUTs, HMD FOV bookmarks, Bourke pages, vr180-convert, spatial-media, Eric Cheng encoding PDF, DaVinci VR180→spatial bookmark | **High**                                                    |
| `convert_2d_to_3d:vr/`         | tiefling (browser 2D→3D, Depth-Anything-V2 ONNX). Bookmarks: MiDaS, ZoeDepth, AdelaiDepth, nunif/iw3, Owl3D, ScopeVR, NVIDIA blogs                                                                                                                                                                                                                                         | **Medium.** For the 2D→3D module                            |
| `invokeai-shift3d/`            | InvokeAI node: depth → pixel shift → stereo pair                                                                                                                                                                                                                                                                                                                           | Low. Naive algorithm; useful as a "what not to do" baseline |
| `VRSwap_win/`                  | Face swap on VR180 SBS through equirect→perspective→equirect                                                                                                                                                                                                                                                                                                               | **Medium.** Pattern for VR face modules                     |
| `vr-players/`                  | Bookmarks: mpv, IINA, uosc, VR-reversal (mpv + v360, VR→2D with head tracking), MD360Player4iOS, vrplayer.io, CShade. `Obwarzanek 1.3.zip` (Unity player, binary only)                                                                                                                                                                                                     | Low to medium                                               |

---

## 3. Projection math (the core)

### 3.1 Conventions (pick one and use it everywhere)

Use v360's conventions, so ffmpeg can serve as the oracle:

- Ray axes: x right, **y down**, z forward.
- Normalized coordinate for pixel i of W: `x = (2i+1)/W − 1`.
- Inverse: `u = (x+1)/2·W − 0.5`. Use this on **both** sides. v360 uses `(W−1)` on the input side, which gives an error of up to 0.5 px at the edges, so expect that difference when comparing against it.
- Rotation: yaw (about Y), then pitch (about X), then roll (about Z), applied as a 3×3 matrix. Precompute the matrix per eye.
- Per output pixel: `ray = out.toRay(x,y)` → `ray = R·ray` → `(u,v,valid) = in.fromRay(ray)`.

### 3.2 Projection catalog

θ is the angle from the optical axis (`acos(vz)`). ρ is the normalized radius, with ρ = 1 at the image-circle edge, which corresponds to fov/2.

| Projection                                  | pixel → ray                                                          | ray → pixel                                                                 |
|---------------------------------------------|----------------------------------------------------------------------|-----------------------------------------------------------------------------|
| **equirect** (360, or partial via fov)      | φ = x·hfov/2, λ = y·vfov/2; v = (cosλ·sinφ, sinλ, cosλ·cosφ)         | φ = atan2(vx, vz), λ = asin(vy); scale by fov/2                             |
| **half-equirect** (VR180)                   | equirect with hfov = vfov = 180                                      | same                                                                        |
| **flat / rectilinear**                      | v = (x·tan(h/2), y·tan(v/2), 1)                                      | (vx/vz, vy/vz)/tan(fov/2); valid if vz > 0                                  |
| **fisheye equidistant**                     | θ = ρ·fov/2                                                          | ρ = θ/(fov/2)                                                               |
| **equisolid**                               | θ = 2·asin(ρ·sin(fov/4))                                             | ρ = sin(θ/2)/sin(fov/4)                                                     |
| **stereographic**                           | θ = 2·atan(ρ·tan(fov/4))                                             | ρ = tan(θ/2)/tan(fov/4)                                                     |
| **orthographic**                            | θ = asin(ρ·sin(fov/2))                                               | ρ = sinθ/sin(fov/2); valid if vz > 0                                        |
| **polynomial fisheye** (new; v360 lacks it) | θ = k1ρ + k2ρ³ + k3ρ⁵ …                                              | invert numerically: Newton, or a 1D LUT over θ                              |
| **cubemap 3×2 / EAC**                       | face from the dominant axis, then (x/z, y/z); EAC: e = (2/π)·atan(c) | default face order `rludfb`; YouTube EAC is 3×2 with the bottom row rotated |

The fisheye models need **per-eye `cx, cy, radius`** in pixels. Real lenses never sit exactly in the middle of their half-frame, and v360 can't express that. Paul Bourke measured Canon's image circle at about 4010 px for 190°, and it varies per body and lens.

The validity test for a fisheye must be a **circle** (ρ ≤ 1). v360 uses a square, so it samples the black corners.

### 3.3 Stereo layouts

Treat the layout as a separate dimension from the projection: `mono | sbs | sbs_rl (eyes swapped) | tb | bt`, each with full or half resolution.

- Half-SBS: each eye is still normalized to [−1, 1], so the projection math is unaffected. Only the output pixel aspect matters (`setsar=1` or the explicit sizes).
- Per-eye parameters: rotation, plus center, radius and FOV for fisheyes. Use **a separate LUT per eye** only when the two eyes differ. If they are identical, one LUT serves both through an x offset.
- Canon dual fisheye: the **left eye is recorded on the right half**. A `swap_eyes` flag, or the `sbs_rl` layout, fixes this.

### 3.4 Calibration ideas (from vr180-convert)

- **Image-circle auto-detect:** scan from the center outward until the luminance falls below a threshold. Better: fit a circle to the edge points of the thresholded mask.
- **Stereo rotation alignment:**
  1. Match features between the eyes (AKAZE), using points at infinity.
  2. Fit the relative rotation by least squares. The answer is the smallest eigenvector of `B = Σ (f_r(a)−f_l(b))ᵀ(f_r(a)−f_l(b))`.
  3. Drop outliers and fit again.

  This fixes vertical disparity, which is the main cause of eye strain.
- **Zero-parallax / convergence:** Bourke uses opposite horizontal off-axis shifts per eye (`-ho ±5`). Equivalently, apply an opposite yaw per eye.

---

## 4. Findings by source

### 4.1 FFmpeg `v360` (design to copy, limits to beat)

**LUT design**
- Each output pixel stores int16 **absolute** source coordinates for a ws×ws tap window plus int16 weights (scale 16385, `>>14`).
- Seam wrap, pole crossing and cube-face lookups are **baked into the coordinates**, so the runtime is a branch-free gather.
- Window size: nearest = 1, bilinear = 2, lagrange9 = 3, cubic/lanczos = 4.
- Separate LUTs are kept for luma and for subsampled chroma.

**Performance**
- The LUT costs 6·ws² B per pixel; for lanczos at 8K that is hundreds of MB.
- Work is split into row slices per thread, for both building the LUT and remapping.
- There is no aarch64 SIMD.

**Stereo**
- One LUT is built for one eye and run twice with an offset (w/2 for sbs, h/2 for tb).
- There are no per-eye parameters.
- sbs in with 2d out gives the left eye only; 2d in with sbs out duplicates the image.

**Alpha mask**
- `in_visible & out_visible` is computed at LUT build time and needs a yuva or gbrap pixel format.
- Without it, invisible pixels sample the clamped edge instead of black.

**Runtime changes**
- Any change through a command rebuilds the whole LUT, which is too slow for interactive head tracking.

**Recipes collected**

- Fisheye 200° → equirect (`vrtool-commands.txt`):
  `v360=dfisheye:e:ih_fov=200:iv_fov=200:h_fov=360:v_fov=180:yaw=-90`
- Canon dual fisheye SBS → VR180 SBS (untested):
  `stereo3d=sbsr:sbsl,v360=fisheye:hequirect:in_stereo=sbs:out_stereo=sbs:ih_fov=190:iv_fov=190:interp=lanczos:w=4096:h=4096`
- VR180 → flat (Interstellar blog):
  `v360=input=equirect:output=flat:ih_fov=180:iv_fov=180:h_fov=93:v_fov=121:in_stereo=sbs:w=1440:h=2560`
  Add `out_stereo=sbs` for flat 3D.
- Lenovo Mirage stills:
  `v360=input=hequirect:output=flat:h_fov=120:v_fov=120:pitch=-15:roll=10:yaw=20:w=2880:h=1620`
  The script also pans yaw from 0 to ±30° frame by frame to make a pan video. That is a ready-made test case for a viewport module.
- EAC stereo → equirect:
  - top-bottom: `v360=eac:e:in_stereo=tb:out_stereo=tb`
  - transposed SBS: `v360=eac:equirect:in_stereo=sbs:in_trans=1:ih_flip=1:out_stereo=tb`
- Layout only, no reprojection: `stereo3d=sbs2l:abl` etc. It only changes the SAR; it does not resample.
- VR180 max-res encode for Quest (`ffmpeg video render.txt`):
  `stereo3d=sbs2l:abl, scale=2880x5760:out_range=full`, yuvj420p, `-aspect 1:2`
  This converts SBS to top-bottom so the frame fits the H.265 level limits.

### 4.2 Reframe360 XL (OFX plugin; Metal and OpenCL source embedded in the Mac binary)

- A per-pixel kernel maps the output to equirect: `dir = (uv.x*2−1, (uv.y*2−1)/aspect, fov)`.
- It blends three directions with `mix()`:
  - fisheye (`θ = r`)
  - tiny-planet stereographic
  - rectilinear (`normalize(R·dir)`)
- The blend gives smooth animated transitions between projections.
- Motion blur: N sub-frames, each with its own rotation and FOV, averaged.
- **This is an almost drop-in template for the Metal tier.** The extracted math is saved in [research/reframe360_kernel.metal](research/reframe360_kernel.metal).

### 4.3 VRSwap (VR face processing)

- Treats the whole 2:1 SBS VR180 frame as **one 360° equirect**, which gives correct perspective crops from either eye with no special cases.
- Steps:
  1. Detect faces on the distorted frame.
  2. Compute θ and φ from the face center.
  3. E2P crop: 90° FOV at 1280².
  4. Swap the face.
  5. P2E back: inverse rays plus a validity mask.
  6. Blend with a 1–2 px Sobel feather. That feather is too thin; use a distance-transform feather instead.
- This maps directly onto MANTLE's FaceDetector, FaceSwap and FaceRestore.


### 4.4 Camera, lens and player facts collected in your notes

| Gear                                            | FOV                              | IPD            | Native output               | Player tag                                                           |
|-------------------------------------------------|----------------------------------|----------------|-----------------------------|----------------------------------------------------------------------|
| Canon RF 5.2mm f/2.8L Dual Fisheye (EOS R5/R5C) | 190°                             | 60 mm          | 8192×4096 30p, eyes swapped | DeoVR `screenType: "rf52"`, `stereoMode: "cuv"`; Skybox `fisheye190` |
| iZugar MKX200 3.8mm (Z CAM K2 Pro / E2)         | 200°                             | 64 mm (K2 Pro) | 5120×2560 60p VR180         | DeoVR `mkx200`; Skybox `MKX200`, `fisheye200`                        |
| VRCA220                                         | 220°                             | ?              | 2900p per eye (SLR)         | `_VRCA220`                                                           |
| Lenovo Mirage                                   | 180 (hequirect stills)           | ?              | `.vr.jpg`                   | —                                                                    |
| Lucidcam                                        | 190° H × 120° V combined         | ?              | —                           | —                                                                    |
| "VR3DSBS" channel footage                       | "fisheye, 140 fov" in HereSphere | —              | —                           | —                                                                    |

**Player filename conventions** (Skybox / DeoVR / HereSphere; from `vr_formats_v1.txt`):

- Layout tags: `_LR / _SBS / _3dh`, `_TB / _OU / _3dv`, `_hsbs`, `_hou`, `fullsbs`.
- Projection and angle tags: `_180`, `_360`, `_F180`, `fisheye190`, `fisheye200` / `mkx200`, `eac360`, `2d_screen`.

Have the writer emit these automatically, so files open correctly without metadata.

**Target resolutions:**
- Quest official max: VR180 5120×2560@30 (H.264) or 2880×5760@30 (H.264/H.265, top-bottom).
- Quest 2 practical: 7680×3840@60 HEVC.
- Vision Pro: MV-HEVC, up to 4320×4320 per eye (10-bit), 30 fps, ≤150 Mbps.

**Headset FOVs for choosing the flat output FOV** (risa2000's HMD geometry DB):
- Quest 3: 108×98°
- Index: 108×109°
- Pimax Crystal Super: 127×117°
- A reasonable default for 2D output is 90–100° per eye. This is a suggestion; I didn't find a source for it.

### 4.5 Metadata (so players auto-detect)

- **Google Spherical v2** (MP4 sample entry):
  - `st3d`: 0 mono, 1 tb, 2 lr, 4 rl.
  - `sv3d/proj`, holding `prhd` (yaw/pitch/roll) plus one of:
    - `equi`: crop bounds. VR180 half-equirect = left/right bounds 0x40000000.
    - `cbmp`: cubemap.
    - `mshp`: mesh, which is what Google VR180 cameras use.
- **Spherical v1:** an XML uuid box. Legacy.
- **Matroska:** `StereoMode` plus a `Projection` element.
- **Apple APMP** (`vexu`):
  - `proj/prji` = rect, equi, hequ or fish.
  - `eyes/stri` (eye order), `hero`, `cams/blin` (baseline in µm), `cmfy/dadj` (disparity adjustment).
  - `hfov` (×1000 degrees).
  - Vision Pro needs **MV-HEVC** for stereo. Encode it with AVAssetWriter/VideoToolbox, or Mike Swanson's `spatial` CLI.
- **Tools:**
  - Google's `spatialmedia` Python injector, e.g. `-i -2 -s left-right -b 0:0:0x40000000:0x40000000` (the bounds are not verified against YouTube).
  - ffmpeg **master** has `-stereo3d:v sbs`, which writes `st3d`/`vexu`. It is not in a release yet, and there is still no CLI option for projection.

### 4.6 2D → 3D

- **tiefling:**
  - Depth model: Depth-Anything-V2-Small, quantized ONNX. Input is a ≤512–1024 square letterbox; no mean/std normalization; min/max normalized output.
  - Depth cleanup: 3×3 **max-dilation of depth**, about 7 times, so the stretch lands on the background. Then smooth where the depth gradient is high.
  - Parallax: `disp ∝ (depth − focus)`, with focus 0.25 as the convergence plane. Image borders are pinned with a smoothstep.
- **invokeai-shift3d:** a forward warp with no z-buffer (the later pixel wins), and holes left for an external inpaint. Avoid this approach.
- **Bookmarked references:**
  - nagadomi **nunif/iw3**: the most complete open 2D→3D video converter, with VR180 output, several depth models and temporal handling. Benchmark against it.
  - MiDaS, ZoeDepth (metric), AdelaiDepth, Apple Depth Pro (its colored depth maps are supported by tiefling).
  - Owl3D and ScopeVR: commercial.

### 4.7 Other tools worth knowing

- **VR-reversal:** an mpv Lua plugin that drives v360 live and records head motion into an ffmpeg render command. This "record a viewport path, then render it" idea maps directly onto a viewport module.
- **DaVinci/Fusion:**
  - Reframe360.
  - Kartavr (Andrew Hazelden's VR toolkit for Fusion).
  - The VR180 → Apple spatial video workflow in Resolve 20.2.
  - Reactor, the package manager.
- **Color:**
  - Insta360 log → Rec.709 `.cube` LUTs (33³ and 65³). A 3D-LUT module in MANTLE would be cheap to add.
  - John Daro's VR180 grading note.
- **HMD distortion:** OSVR distortionizer, and risa2000's hmdq tool and database.

---

## 5. MANTLE today: what helps, what blocks

**Helps**
- Module graph, threaded modules, and export mode (frame-exact, no drops when the source is a file).
- HTTP property control, with live property callbacks (`addFilterParameter`).
- VideoWriter with the VideoToolbox HEVC and ProRes encoders, plus audio copy.
- ONNX Runtime with the CoreML provider (for the depth model).
- Existing face pipeline.
- `FunhouseMirror` already shows the per-frame `cv::remap` pattern.

**Blocks / needs work**

| Issue                                                                                         | Where                       | Impact on VR                                                                                       |
|-----------------------------------------------------------------------------------------------|-----------------------------|----------------------------------------------------------------------------------------------------|
| Decoding with `cv::VideoCapture` (CPU, BGR)                                                   | `VideoModule.cpp:66`        | 8K HEVC decode on the CPU is the first bottleneck                                                  |
| `ImageFilterModule::update()` does `src->clone()` per frame, and the output is the input size | `ImageFilterModule.cpp`     | 100 MB copy per 8K frame. Projection outputs differ in size, so the VR modules need their own base |
| Frames are BGR 8-bit                                                                          | everywhere                  | 3 B/px. YUV420 would halve the bandwidth, and 10-bit is lost (Canon and Z CAM shoot 10-bit log)    |
| Raw frames are piped to ffmpeg                                                                | `VideoWriterModule.cpp:546` | 8K BGR over a pipe is about 3 GB/s at 30 fps; this is the limit for the CPU tier                   |
| No container metadata                                                                         | VideoWriter                 | Players won't auto-detect SBS/180                                                                  |

---

## 6. Proposed modules

### 6.1 Core library `src/vr/` (not a module)

```cpp
namespace mantle::vr {
enum class Proj { Equirect, HalfEquirect, Flat, Fisheye, Equisolid, Stereographic,
                  Orthographic, FisheyePoly, Cubemap, EAC };
enum class Layout { Mono, SBS, SBS_RL, TB, BT };  // + bool half

struct EyeParams {          // per eye
  double cx = 0.5, cy = 0.5, radius = 0.5;   // fisheye circle, normalized to the eye rect
  double yaw = 0, pitch = 0, roll = 0;       // per-eye correction
  std::array<double,6> poly{};               // FisheyePoly k1..k6
};
struct ProjSpec { Proj proj; double hfov, vfov; Layout layout; bool half; EyeParams eye[2]; };

cv::Vec3d toRay(const ProjSpec&, int eye, double x, double y, bool *valid);
cv::Point2d fromRay(const ProjSpec&, int eye, const cv::Vec3d&, bool *valid);

struct RemapLUT {           // per eye; shared when both eyes are identical
  cv::Mat map1, map2;       // cv::convertMaps → CV_16SC2 + CV_16UC1 (fixed point, about 2× faster than float)
  cv::Mat valid;            // 8U mask, for alpha or black fill
  cv::Rect srcRect, dstRect;
};
// Cache key = hash(in spec, out spec, global rotation, sizes, interp); built with cv::parallel_for_.
std::shared_ptr<const RemapLUT> getLUT(const ProjSpec& in, const ProjSpec& out, ...);
}
```

- Write the remap straight into the eye ROI of a preallocated output Mat. No intermediate per-eye Mats.
- Lens profiles live as small JSON or text files in `data/lenses/*.txt` (e.g. `canon-rf52.txt`, `mkx200.txt`, `generic-180.txt`) and are loaded via a `lens` property.
- Unit-test it with round trips: `fromRay(toRay(p)) == p` for every projection.

### 6.2 Modules

| Module                                                                               | Purpose                                                                                                                                                                                                                                                                    | Key properties                                                                                                                                                                                                                                             | Phase     |
|--------------------------------------------------------------------------------------|----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|-----------|
| **`VRLayout`**                                                                       | Layout conversion with no reprojection: sbs↔tb, half↔full, swap eyes, pick L/R → mono, mono → sbs, crop each eye to its image circle                                                                                                                                       | `in_layout`, `out_layout`, `half`, `swap`, `eye`                                                                                                                                                                                                           | 1         |
| **`VRProject`**                                                                      | Main converter: any projection and layout to any other, per-eye calibration, one remap                                                                                                                                                                                     | `lens` (preset), `in_proj`, `in_fov_h/v`, `in_layout`, `swap_eyes`, `l_cx/l_cy/l_r`, `r_…`, `out_proj`, `out_fov_h/v`, `out_layout`, `eye_w/eye_h`, `yaw/pitch/roll`, `interp` (nearest/linear/cubic/lanczos), `outside` (black/alpha/edge), `supersample` | 1         |
| **`VRViewport`**                                                                     | VR → flat virtual camera. yaw/pitch/fov are live; it can follow the `faces` input, auto-reframing on a subject (nothing in the reviewed tools does this); it can record or play a path file like VR-reversal                                                               | `fov`, `yaw/pitch/roll`, `follow` (off/face/path), `smooth`, `stereo_out` (2D/SBS)                                                                                                                                                                         | 2         |
| **`VRCalibrate`**                                                                    | Image-circle detection per eye, stereo rotation fit (AKAZE + quaternion least squares), horizon level. Writes a lens profile file that `VRProject` loads                                                                                                                   | `samples`, `save_to`                                                                                                                                                                                                                                       | 2         |
| **`VRFaceUnwarp` / `VRFaceRewarp`**                                                  | Pair of modules: E2P crops around each face → existing FaceSwap/FaceRestore → P2E back, with a distance-transform feather. Brings MANTLE's face stack to VR180                                                                                                             | `fov`, `crop_size`, `feather`                                                                                                                                                                                                                              | 3         |
| **`Depth`** + **`Depth2Stereo`**                                                     | Depth-Anything-V2 through `OnnxModel` (CoreML), with temporal EMA. Then: max-dilate depth, backward warp, `disp = k·(d−focus)` split ±½ per eye, fill holes with background stretch or `cv::inpaint` Telea. Outputs flat SBS, or feeds `VRProject` (flat → VR180 "screen") | `model`, `strength`, `focus`, `dilate`, `fill`                                                                                                                                                                                                             | 3         |
| **`Lut3D`**                                                                          | `.cube` grading LUT (Insta360, Canon log → 709)                                                                                                                                                                                                                            | `file`, `strength`                                                                                                                                                                                                                                         | 2 (small) |
| **`VideoHW`** (source)                                                               | AVAssetReader / VideoToolbox HW decode, 10-bit aware, frame-exact                                                                                                                                                                                                          | `filename`, `format` (bgr/nv12/p010)                                                                                                                                                                                                                       | 1–2       |
| **VideoWriter: `vr_meta`**                                                           | After closing the file: inject st3d/sv3d (built in, or by calling `spatialmedia`), Matroska `stereo_mode`, and the filename tag (`_180_LR`, `_fisheye190`…). APMP/MV-HEVC later, via AVAssetWriter                                                                         | `vr_meta` (none/google/mkv/apple), `vr_tag_filename`                                                                                                                                                                                                       | 2         |

Presets: `vr-canon-rf52-to-vr180.txt`, `vr-mkx200-to-vr180.txt`, `vr-vr180-to-flat.txt`, `vr-viewport-follow-face.txt`, `vr-faceswap-vr180.txt`, `vr-2d-to-3d.txt`, all under a `# category: VR` header. Add the module group `['VR', [...]]` in `gui/html/js/modulegroups.js`.

---

## 7. Speed strategy

1. **Build the LUT once, apply it each frame.** The LUT changes only when properties change. Rebuild it in a background thread and keep using the old one until the new one is ready, so the video never stalls during GUI edits.
2. **Use fixed-point maps.** `cv::convertMaps(..., CV_16SC2)` plus `INTER_LINEAR` is the fast path in OpenCV. Reserve cubic or lanczos for offline export (a per-module `quality` property, raised automatically in export mode).
3. **Map memory:**
   - 4096×4096 per eye ≈ 100 MB in fixed point; an identical LUT is shared by both eyes.
   - Float maps take twice that, and a v360-style lanczos LUT takes about 16×.
4. **One pass for any conversion.** Fisheye SBS → flat never goes through equirect.
5. **YUV path (later):** remap Y at full resolution and UV at half: half the bytes of BGR, and 10-bit capable. This needs the frame format in DataStream to carry NV12/P010.
6. **Coarse LUT:**
   - Store source coordinates only every 16 px and interpolate bilinearly per pixel. The maps are about 1/256 the size, so rebuilds are effectively instant.
   - The error is negligible for smooth projections. Check near the image-circle edge and the poles.
   - On CPU: build the coarse grid, then `cv::resize(INTER_LINEAR)` it up to full-size maps, which is cheap and avoids the full ray math per pixel. On GPU: interpolate in the kernel.
7. **Metal tier:**
   - A compute kernel computes `toRay → R → fromRay` per pixel. There is no LUT, so parameter changes are free (needed for a live viewport and head tracking), and the hardware sampler does the bilinear filtering.
   - Reframe360's Metal kernel is the template.
   - Start as a drop-in inside `VRProject` (upload `cv::Mat` to an `MTLTexture`, run the kernel, read back), then move to frames that stay on the GPU.
8. **Fully GPU path (8K target):** VideoToolbox decode to a `CVPixelBuffer` → `CVMetalTextureCache` → kernel → `CVPixelBuffer` → VideoToolbox encode. There are no CPU copies; the M-series media engines handle 8K HEVC. Two ways to build it:
   - A new DataStream type `"MTLTexture"`, used by the VR modules.
   - A separate headless `mantle-vrconvert` CLI that reuses `src/vr/` for batch work.
9. **Framework fixes** (help everything):
   - Let sources publish a new refcounted `cv::Mat` per frame, so consumers can take shallow copies instead of `clone()`.
   - Add a `ProjectionModuleBase` whose output size differs from its input size.

Rough expectations, to be benchmarked, not measured:
- Tier 1 at 4K SBS output with bilinear: well under 10 ms per frame.
- Tier 1 at 8K: limited by decode, copies and the pipe rather than the remap.
- The Metal tier should do 8K SBS in a few ms per frame for the kernel itself.

---

## 8. Testing

- **Golden tests against ffmpeg:**
  1. Render a test pattern (a grid with eye labels) through `v360` with matching parameters.
  2. Compare with PSNR > 40 dB, or a max per-pixel error, ignoring a 1 px border because of v360's half-pixel bug.
  3. Add this to `tests/integration` (Python + uv already in place).
- **Round-trip property tests per projection.**
- **Fixtures:** short clips (2 s) for Canon RF5.2, MKX200, VR180 equirect and EAC, plus the Lenovo `.vr.jpg`. Place them in `tests/fixtures/`, or download them like the models if they are large.
- **Benchmark presets** `bench-vr-*.txt` read `/pipeline/stats` for ms per frame at 4K and 8K.

---

## 9. Roadmap

| Phase | Deliverable                                                                                                                                     | Done when                                                                                                       |
|-------|-------------------------------------------------------------------------------------------------------------------------------------------------|-----------------------------------------------------------------------------------------------------------------|
| **0** | `src/vr/` math + LUT cache + unit tests; `ProjectionModuleBase`                                                                                 | Round-trip tests pass; LUTs match v360                                                                          |
| **1** | `VRLayout`, `VRProject` (CPU), lens presets (Canon RF5.2, MKX200, VRCA220, generic 180/190/200), coarse LUT, VR presets | Canon SBS → VR180 SBS, VR180 → flat, flat → VR180 screen, EAC → equirect all work in the GUI; golden tests pass |
| **2** | `VRViewport` (follow face, path record and replay), `VRCalibrate`, VideoWriter `vr_meta` + filename tags, `Lut3D`, `VideoHW` decode             | Output opens correctly in DeoVR, Skybox and HereSphere without manual settings; 4K real time                    |
| **3** | Metal kernel in `VRProject`; `VRFaceUnwarp`/`Rewarp`; `Depth` + `Depth2Stereo`                                                                  | 8K SBS export at ≥ the source frame rate; face swap works on VR180                                              |
| **4** | GPU-resident frames or a `mantle-vrconvert` CLI; APMP/MV-HEVC output for Vision Pro                                                             | Zero-copy 8K pipeline; files are recognized as spatial on Vision Pro                                            |

---

## 10. Open questions

1. Which cameras do you actually shoot with or receive footage from? Their lens profiles get priority.
2. Is the main use **batch export** (quality and throughput) or **live preview** (latency)? This decides whether Metal or the CPU path comes first.
3. Is Vision Pro (MV-HEVC) a target, or is Quest-class SBS HEVC enough?
4. Should 10-bit be preserved end to end? That touches DataStream frame formats across the whole framework.
