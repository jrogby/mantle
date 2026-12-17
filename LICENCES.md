# Third-party licenses

MANTLE itself is distributed under the Q Public License 1.0 (see `LICENSE`).
The components below keep their own licenses.

## Bundled source (`contrib/`)

| Component                                                          | License                                         | Notes                                                                        |
| ------------------------------------------------------------------ | ----------------------------------------------- | ---------------------------------------------------------------------------- |
| PTypes 2.1.1 (Hovik Melikyan)                                      | zlib-style, see `contrib/ptypes-2.1.1/LICENSE`  | threads/sync primitives                                                      |
| libfidtrack (reacTIVision, Ross Bencina, Martin Kaltenbrunner)     | LGPL 2.1, see `contrib/libfidtrack/license.txt` | statically linked; full source is included so it can be rebuilt and relinked |
| bitmap_munkres (`match.c`, from mtdev, Henrik Rydberg / Canonical) | MIT, header of `contrib/bitmap_munkres/match.c` | blob assignment                                                              |

## Bundled data (`data/`)

| File                                                              | License                                                  |
| ----------------------------------------------------------------- | -------------------------------------------------------- |
| `data/models/face_detection_yunet_2023mar.onnx` (YuNet, Shiqi Yu) | MIT, `data/models/LICENSE-yunet`                         |
| `data/models/iris_landmark.tflite` (MediaPipe)                    | Apache 2.0, `data/models/LICENSE-mediapipe`              |
| `data/haarcascades/*.xml` (OpenCV)                                | Intel License Agreement (BSD-style), in each file header |

## Downloaded models (`scripts/download-models.sh`, not distributed)

These are fetched by the user and are **not** part of this repository or the
release archives. Their licenses differ, and several only allow
non-commercial or research use. Check each before using results publicly.

| Model                                      | Upstream                  | Typical license (verify at the source)               |
| ------------------------------------------ | ------------------------- | ---------------------------------------------------- |
| inswapper 128 / moderno faceswap core      | InsightFace / ModernoTech | non-commercial research                              |
| ArcFace w600k r50 recognizer               | InsightFace               | non-commercial research                              |
| SCRFD detectors                            | InsightFace / ModernoTech | non-commercial research                              |
| GFPGAN 1.4                                 | TencentARC                | Apache 2.0 (check model card)                        |
| CodeFormer                                 | S-Lab, NTU                | S-Lab License 1.0, non-commercial                    |
| GPEN-256                                   | Yang et al. / ModernoTech | check model card                                     |
| face occluder mask                         | FaceFusion assets         | check model card                                     |
| YOLOv9-t Wholebody34 head detector         | PINTO0309                 | MIT                                                  |
| DEIMv2 Wholebody49 head detectors          | PINTO0309 / Intellindust  | Apache 2.0 per PINTO; official DEIMv2 non-commercial |
| HRFFA landmarks                            | PINTO0309                 | code MIT; weights not stated (research datasets)     |
| HFHPE head pose                            | PINTO0309                 | code MIT; weights not stated                         |
| 6DRepNet360 head pose                      | Hempel et al. / PINTO0309 | code MIT; trained on research datasets               |
| FRAN age                                   | FaceFusion assets         | MIT per FaceFusion                                   |
| LivePortrait (FaceFusion export)           | Kuaishou / FaceFusion     | MIT                                                  |
| Real-ESRGAN x4plus / x2plus / general-x4v3 | Xintao Wang / TencentARC  | BSD-3-Clause                                         |
| BSRGAN x4 / x2                             | Kai Zhang (cszn)          | Apache 2.0                                           |
| 4x-UltraSharp, 4x-UltraMix_Smooth          | Kim2091                   | CC BY-NC-SA 4.0, non-commercial                      |
| TSPAN 2x-AnimeUp                           | Kim2091                   | code Apache 2.0; weights CC BY-NC-SA 4.0             |
| RealBasicVSR x4 (ONNX: streamdock-dev)     | Chan et al. (CVPR 2022)   | Apache 2.0                                           |
| VideoToolbox super resolution              | Apple (macOS 26)          | part of macOS, Apple SDK terms                       |

## Published formulas (re-implemented in MANTLE's own shaders)

`src/modules/ToneMapGpu.mm` writes these tone curves from their published
descriptions. No third-party code is bundled. Check upstream if you reuse the
constants elsewhere.

| Curve                     | Source                                                                    |
| ------------------------- | ------------------------------------------------------------------------- |
| BT.2390 EETF, PQ, HLG     | ITU-R BT.2390, BT.2100 and BT.2408 (ITU recommendations)                  |
| ACES fit                  | Stephen Hill's fit of the ACES RRT + ODT (BakingLab, MIT)                 |
| AgX (minimal fit)         | Troy Sobotka's AgX; the polynomial fit and matrices as published by Benjamin Wrensch |
| Hable filmic curve        | John Hable, "Uncharted 2: HDR Lighting" (GDC 2010)                        |
| Mobius, extended Reinhard | mpv / libplacebo tone mapping (Mobius); Reinhard et al. 2002              |

## Runtime dependencies (installed via Homebrew, not bundled)

OpenCV (Apache 2.0), ONNX Runtime (MIT), libevent (BSD-3), cJSON (MIT),
liblo (LGPL 2.1), FFmpeg (LGPL/GPL depending on build).
