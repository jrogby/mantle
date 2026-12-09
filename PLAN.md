# MANTLE plan

## 1.1 Hardware decode in VideoModule
- Support HW-accelerated decoders (VideoToolbox), like encoders in VideoWriter.
- Add missing performance millis for VideoModule.
- Target: 8K. Keep frames in GPU memory, avoid copies (merges with 2.2).

Measured 2026-12-09 (M3 Max, 810 frames, decode only):

| Source | 4K HEVC | 8K HEVC |
|---|---|---|
| OpenCV/FFmpeg software → BGR (today) | 357 fps, 29.5 ms CPU/frame | 148 fps, 90.6 ms CPU/frame |
| ffmpeg -hwaccel videotoolbox → BGR | 135 fps, 8.6 ms CPU | 47 fps, 38.2 ms CPU |
| AVAssetReader (VideoToolbox) → NV12 | 732 fps, 0.36 ms CPU | 187 fps, 0.78 ms CPU |
| AVAssetReader (VideoToolbox) → BGRA | 279 fps, 0.61 ms CPU | 82 fps, 0.97 ms CPU |

- OpenCV ignores CAP_PROP_HW_ACCELERATION on macOS: needs own decoder.
- AVAssetReader output is IOSurface-backed CVPixelBuffer: zero-copy CPU view
  (unified memory, lock base address) and zero-copy Metal texture (CVMetalTextureCache).
- Cost is in format conversion/copies, not decoding: convert on GPU, not CPU.

## 1.2 Implement auto rotatation when face not found like in videomaster

## 2.1 Threading performance
- Measure: no modules threaded / some / all threaded.
- Compare fps, per-module millis, latency.
- Change default threading if another mode wins.

## 2.2 Full GPU path
- VideoToolbox decode → CVPixelBuffer → CVMetalTextureCache → Metal kernel → CVPixelBuffer → VideoToolbox encode.
- No CPU copies; M-series media engines do encode/decode.
- May need new DataStream type `MTLTexture`. BGR and RGB formats unclear what is best for fastest speeds..
- Open question: performance impact? Benchmark against current CPU path.
- Use of shaders? Resource in multigrid-raytrace-metal and other places like reframe360! Ask!
- Prepared for perspective transforms and other conversions for example to process VR video.
- Good stuff in VR-MODULES-PLAN.md - ASK!

## 2.3 Framework: refcounted frames, no clone()
- Sources publish new refcounted `cv::Mat` per frame; consumers take shallow copies instead of `clone()`.
- Open question: good idea? Check that no module writes into its input in place.

## 3.1 Settings must be connected to model loaded, so settings can be different for different models.
For example, if a model is trained on 256x256 images, then the settings should be different than for a model trained on 512x512 images.
Module settings are not well organized and hard to navigate now. We need to make it easier to control a given model.

## 6. Add expression and morph modules
- More info from FACE_EDITING_RECOMMENDATIONS.md - ASK! Same as above.

## 7. Decide on new models
- From SHARED_MODELS_PLAN.md and the rest of the documents .. ASK!
