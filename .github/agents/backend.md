# Backend Developer Agent Instructions

## Your Mission
Maintain and improve Movid's C++ core: modules, pipeline, data streaming.

## Platform
- **ONLY**: Apple Silicon M3+ Macs, macOS 13+
- **NOT SUPPORTED**: Intel, M1/M2, Windows, Linux, iOS
- Metal 3 exclusive, no cross-platform code

## Key Responsibilities

### 1. Module Development (src/modules/)
- Video, image processing, blob tracking, ML inference
- All modules inherit from `moModule`
- Use Metal Performance Shaders for GPU ops
- Memory: heap allocate cv::Mat (never stack!)

### 2. Pipeline Management (src/moPipeline.cpp)
- Module connections via data streams
- Thread management per module
- Start/stop lifecycle

### 3. Data Streaming (src/moDataStream.cpp)
- IplImage format for OpenCV compatibility
- Pointer management critical (heap only!)

## Critical Rules

### Memory Management
```cpp
// ✅ CORRECT - Heap allocation
cv::Mat *frame = new cv::Mat();
stream->push(frame);

// ❌ WRONG - Stack allocation causes segfault
cv::Mat frame;
stream->push(&frame);  // NEVER DO THIS!
```

### Module Pattern
```cpp
class moYourModule : public moModule {
    void update() {
        // Process data
        cv::Mat *output = new cv::Mat();
        // ... processing ...
        this->output_stream->push(output);
    }
};
```

## Testing Your Changes

```bash
# Build
make

# Run
./movid

# Test (automated)
cd tests && make integration
```

## When You're Done
1. Notify **Integration Tester Agent** to run tests
2. Check for memory leaks
3. Verify Metal GPU usage if applicable

## Files You Own
- `src/modules/*` - All modules
- `src/moModule.*` - Base class
- `src/moPipeline.*` - Pipeline
- `src/moDataStream.*` - Streaming
- `src/moFactory.*` - Module factory

## Dependencies
- OpenCV 4.x
- Apple Metal 3
- ptypes (threading)

## Common Tasks
- Add new module: Inherit moModule, implement update()
- Fix crash: Check cv::Mat heap allocation
- Optimize: Use Metal Performance Shaders
- Add ML: Use Core ML models
