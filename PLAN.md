# MANTLE plan

## 1. Fix warnings from slot 4 pipeline
- Run pipeline saved in `presets/slots/` slot 4, collect warnings, fix each.

## 1.1 Hardware decode in VideoModule
- Support HW-accelerated decoders (VideoToolbox), like encoders in VideoWriter.
- Add missing performance millis for VideoModule.

## 1.2 Implement auto rotatation when face not found like in videomaster

## 2.1 Threading performance
- Measure: no modules threaded / some / all threaded.
- Compare fps, per-module millis, latency.
- Change default threading if another mode wins.

## 2.2 Full GPU path
- VideoToolbox decode → CVPixelBuffer → CVMetalTextureCache → Metal kernel → CVPixelBuffer → VideoToolbox encode.
- No CPU copies; M-series media engines do encode/decode.
- May need new DataStream type `MTLTexture`.
- Open question: performance impact? Benchmark against current CPU path.
- Use of shaders? Resource in multigrid-raytrace-metal and other places like reframe360! Ask!
- Prepared for perspective transforms and other conversions for example to process VR video.
- Good stuff in VR-MODULES-PLAN.md - ASK!

## 2.3 Framework: refcounted frames, no clone()
- Sources publish new refcounted `cv::Mat` per frame; consumers take shallow copies instead of `clone()`.
- Open question: good idea? Check that no module writes into its input in place.

## 6. Add expression and morph modules
- More info from FACE_EDITING_RECOMMENDATIONS.md - ASK!

## 7. Decide on new models
- From SHARED_MODELS_PLAN.md and the rest of the documents .. ASK!
