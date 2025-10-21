# Pipeline Configuration Guide

## Overview

Movid uses simple text-based configuration files to define processing pipelines. This approach allows for easy creation, modification, and sharing of vision processing workflows, including ML model integration.

## Pipeline Configuration Format

Pipeline presets are stored as `.txt` files in the `presets/` directory. Each line in the file represents either a module configuration or a connection between modules.

### Basic Syntax

```
# Comments start with #
ModuleName:name property1=value1 property2=value2
name.output -> OtherModule:other.input
```

## Core Concepts

### Modules

Modules are the building blocks of a pipeline. Each module:
- Performs a specific processing task
- Has configurable properties
- Can have input and output data streams
- Can be threaded independently

### Data Streams

Data streams connect modules together, passing images or data between processing stages.

## Simple Examples

### Example 1: Camera to Display

```
# Simple camera display pipeline
moCamera:camera device=0 width=640 height=480
moImageDisplay:display title="Camera Feed"

camera.output -> display.input
```

### Example 2: Camera with Threshold

```
# Camera with thresholding
moCamera:camera device=0 width=640 height=480
moGrayScale:gray
moThreshold:threshold value=128
moImageDisplay:display

camera.output -> gray.input
gray.output -> threshold.input
threshold.output -> display.input
```

## ML Model Integration

Movid extends the simple pipeline configuration to support ML models seamlessly.

### Face Detection Pipeline

```
# Real-time face detection
moCamera:camera device=0 width=1280 height=720
moFaceDetection:detector model=retinaface.mlmodel gpu=true
moImageDisplay:display overlay=true

camera.output -> detector.input
detector.output -> display.input
```

### Face Swapping Pipeline

```
# Real-time face swap
moCamera:camera device=0 width=1280 height=720 fps=60
moFaceDetection:detector model=retinaface.mlmodel threshold=0.9
moFaceLandmarks:landmarks model=3ddfa.mlmodel
moFaceSwap:swapper model=simswap.mlmodel target_image=target.jpg blend=true
moImageDisplay:display

camera.output -> detector.input
detector.output -> landmarks.input
landmarks.output -> swapper.input
swapper.output -> display.input
```

### Pose Estimation Pipeline

```
# Body pose tracking
moCamera:camera device=0 width=1920 height=1080
moPoseEstimation:pose model=openpose.mlmodel gpu=true skeleton=true
moImageDisplay:display
moTuio2:tuio port=3333

camera.output -> pose.input
pose.output -> display.input
pose.keypoints -> tuio.input
```

## ML Model Properties

### Common Properties

All ML modules support these common properties:

- `model` - Path to the ML model file (.mlmodel, .onnx)
- `gpu` - Enable GPU acceleration (true/false)
- `batch_size` - Number of frames to batch for inference
- `threshold` - Confidence threshold for detections (0.0-1.0)
- `cache` - Cache model in memory (true/false)

### Face Detection Properties

```
moFaceDetection:detector \
  model=retinaface.mlmodel \
  gpu=true \
  min_size=40 \
  threshold=0.9 \
  nms_threshold=0.4
```

### Face Swap Properties

```
moFaceSwap:swapper \
  model=simswap.mlmodel \
  target_image=face.jpg \
  blend=true \
  blend_ratio=0.8 \
  color_correction=true \
  gpu=true
```

### Pose Estimation Properties

```
moPoseEstimation:pose \
  model=openpose.mlmodel \
  skeleton=true \
  keypoint_threshold=0.3 \
  num_people=5 \
  gpu=true
```

## Advanced Features

### Threading

Enable threading for specific modules to improve performance:

```
moCamera:camera device=0 width=1920 height=1080
moFaceDetection:detector model=retinaface.mlmodel gpu=true threaded=true
moFaceSwap:swapper model=simswap.mlmodel gpu=true threaded=true
moImageDisplay:display

camera.output -> detector.input
detector.output -> swapper.input
swapper.output -> display.input
```

### Multiple Outputs

Some modules can output to multiple destinations:

```
moCamera:camera device=0
moGrayScale:gray
moBlobFinder:blobs threshold=128
moImageDisplay:display1 title="Original"
moImageDisplay:display2 title="Blobs"
moTuio:tuio port=3333

camera.output -> gray.input
camera.output -> display1.input
gray.output -> blobs.input
blobs.output -> display2.input
blobs.blobs -> tuio.input
```

### Conditional Processing

Use mask modules to control processing flow:

```
moCamera:camera
moFaceDetection:detector model=retinaface.mlmodel
moMask:mask
moFaceSwap:swapper model=simswap.mlmodel target_image=target.jpg
moCombine:combine mode=alpha
moImageDisplay:display

camera.output -> detector.input
detector.output -> mask.regions
camera.output -> swapper.input
swapper.output -> combine.input1
camera.output -> combine.input2
mask.output -> combine.mask
combine.output -> display.input
```

## Model Management

### Model Paths

Models can be specified using:
- Relative paths: `model=models/facenet.mlmodel`
- Absolute paths: `model=/usr/local/share/movid/models/facenet.mlmodel`
- Environment variables: `model=$MOVID_MODELS/facenet.mlmodel`

### Model Formats

Supported model formats:
- **Core ML** (.mlmodel) - Primary format for macOS
- **ONNX** (.onnx) - Cross-platform format
- **TensorFlow Lite** (.tflite) - Future support

### Model Caching

Enable model caching for faster startup:

```
moFaceDetection:detector \
  model=large_model.mlmodel \
  cache=true \
  cache_dir=/tmp/movid_cache
```

## Performance Optimization

### GPU Acceleration

Always enable GPU for ML modules on supported platforms:

```
# macOS with Metal
moFaceSwap:swapper model=simswap.mlmodel gpu=true

# Linux with OpenCL
moFaceSwap:swapper model=simswap.onnx gpu=true backend=opencl
```

### Batch Processing

Use batching for higher throughput (at cost of latency):

```
moFaceDetection:detector \
  model=retinaface.mlmodel \
  batch_size=4 \
  gpu=true
```

### Resolution Optimization

Process at lower resolution for ML, upscale for display:

```
moCamera:camera width=1920 height=1080
moRoi:roi width=640 height=360
moFaceDetection:detector model=retinaface.mlmodel
moJustify:upscale width=1920 height=1080
moImageDisplay:display

camera.output -> roi.input
roi.output -> detector.input
detector.output -> upscale.input
upscale.output -> display.input
```

## Complete Examples

### Real-Time Face Swap Studio

```
# Professional face swap pipeline
moCamera:camera device=0 width=1920 height=1080 fps=60
moFaceDetection:detector model=retinaface.mlmodel gpu=true threshold=0.95
moFaceLandmarks:landmarks model=3ddfa_v2.mlmodel gpu=true
moFaceAlignment:align size=256 padding=0.3
moFaceSwap:swapper model=simswap_512.mlmodel gpu=true blend=true color_correction=true
moImageDisplay:display title="Face Swap Studio" fullscreen=false
moVideoEncoder:recorder codec=h265 quality=high output=output.mp4

camera.output -> detector.input
detector.faces -> landmarks.input
landmarks.output -> align.input
align.output -> swapper.input
swapper.output -> display.input
swapper.output -> recorder.input
```

### Multi-Person Pose Tracking

```
# Track multiple people and send via OSC
moCamera:camera device=0 width=1280 height=720
moPoseEstimation:pose model=openpose.mlmodel gpu=true num_people=10
moImageDisplay:display overlay_skeleton=true
moOSC:osc host=localhost port=7000 protocol=/pose

camera.output -> pose.input
pose.output -> display.input
pose.keypoints -> osc.input
```

### Background Replacement

```
# Real-time background replacement
moCamera:camera device=0 width=1920 height=1080
moSemanticSegmentation:segment model=deeplabv3.mlmodel class=person
moImage:background path=virtual_bg.jpg
moCombine:composite mode=mask
moImageDisplay:display

camera.output -> segment.input
segment.mask -> composite.mask
camera.output -> composite.foreground
background.output -> composite.background
composite.output -> display.input
```

## JSON Configuration (Alternative)

For programmatic pipeline generation, JSON format is also supported:

```json
{
  "pipeline": "face_swap",
  "modules": [
    {
      "type": "moCamera",
      "name": "camera",
      "properties": {
        "device": 0,
        "width": 1920,
        "height": 1080,
        "fps": 60
      }
    },
    {
      "type": "moFaceDetection",
      "name": "detector",
      "properties": {
        "model": "retinaface.mlmodel",
        "gpu": true,
        "threshold": 0.9
      }
    },
    {
      "type": "moFaceSwap",
      "name": "swapper",
      "properties": {
        "model": "simswap.mlmodel",
        "target_image": "target.jpg",
        "gpu": true
      }
    }
  ],
  "connections": [
    {"from": "camera.output", "to": "detector.input"},
    {"from": "detector.output", "to": "swapper.input"}
  ]
}
```

## Best Practices

1. **Use GPU acceleration** for ML models when available
2. **Enable threading** for independent processing stages
3. **Optimize resolution** - don't process at full resolution if not needed
4. **Cache models** to reduce startup time
5. **Use appropriate thresholds** for your use case
6. **Monitor performance** - aim for 60+ FPS for real-time
7. **Test on target hardware** - especially Apple Silicon for Metal optimization

## Troubleshooting

### Model Not Found
- Check model path is correct
- Verify model file exists
- Check file permissions

### Low FPS
- Enable GPU acceleration
- Reduce input resolution
- Enable threading
- Use smaller/faster models
- Check system resources

### High Memory Usage
- Disable model caching if not needed
- Reduce batch size
- Use quantized models
- Close unused modules

## See Also

- Available modules: `docs/modules.md`
- ML models guide: `docs/ml_models.md`
- Performance tuning: `docs/performance.md`
- API reference: `docs/api.md`
