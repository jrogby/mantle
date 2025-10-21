# Contributing to Movid

Thank you for your interest in contributing to Movid! This document provides guidelines for contributing to the project.

## 🎯 Project Vision

Movid is an Apple Silicon M3+ exclusive, ultra-high-performance, ML-capable computer vision framework:

- **Real-time Performance**: 120+ FPS processing for 1080p video on M3+
- **ML Integration**: Face swapping, pose estimation, object detection with simple pipeline configuration
- **GPU Acceleration**: Apple Metal 3 exclusively with ray tracing and mesh shaders
- **Modular Design**: Flexible, composable processing pipelines with Core ML model support
- **Modern Codebase**: C++20, Python 3.11+, Apple frameworks, Metal 3
- **Platform**: macOS on Apple Silicon M3+ ONLY (M3, M3 Pro, M3 Max, M3 Ultra, M4+)
- **Minimum**: macOS 13+, 8GB RAM, no Intel support, no M1/M2, no iOS/iPadOS

## 🔧 Development Requirements

### Required Tools

- **Xcode**: 15.0 or later with Command Line Tools
- **C++ Compiler**: Clang with C++20 support
- **Python**: 3.11 or later (Python 2 is NOT supported)
- **CMake**: 3.25 or later (optional, SCons is primary)
- **OpenCV**: 4.8+ with Metal backend (installed via Homebrew)
- **Git**: For version control

### Platform Requirements

**macOS on Apple Silicon M3+ (ONLY Supported Platform):**
- **Required Hardware**: Mac with M3, M3 Pro, M3 Max, M3 Ultra, or M4+
- **macOS Version**: macOS 13 (Ventura) minimum, macOS 14 (Sonoma) or later recommended
- **Memory**: 8GB unified memory minimum, 16GB+ strongly recommended
- **Storage**: SSD with at least 10GB free space
- Xcode 15+ with Command Line Tools
- Apple Metal 3 framework
- Core ML framework
- MetalPerformanceShaders framework
- 16-core Neural Engine (standard on M3)

**NOT Supported (All Removed):**
- ❌ Intel Macs (removed completely)
- ❌ M1 or M2 chips (removed - M3+ only for Metal 3 features)
- ❌ iOS/iPadOS (removed - macOS only)
- ❌ Windows, Linux, BSD, and all other platforms
- ❌ Any non-ARM64 architecture

## 📝 Code Standards

### C++ Code

**Style Guidelines:**
- Follow Google C++ Style Guide with project conventions
- Use C++17 minimum, C++20 preferred
- Use modern C++ features (smart pointers, auto, constexpr)
- Use `camelCase` for functions/methods
- Use `PascalCase` for classes
- Use `UPPER_SNAKE_CASE` for constants

**Example:**
```cpp
#include <memory>
#include <string_view>

class ImageProcessor {
public:
    explicit ImageProcessor(std::string_view name);

    auto processFrame(const cv::Mat& input) -> cv::Mat;

private:
    std::unique_ptr<MetalBackend> metalBackend_;
    std::string name_;
};
```

**Performance Requirements:**
- Optimize for real-time processing
- Minimize allocations in hot paths
- Use GPU acceleration where possible
- Profile critical code paths
- Consider cache-friendly data structures

### Python Code

**Style Guidelines:**
- Follow PEP 8
- Use Black formatter
- Include type hints
- Use `snake_case` for functions/variables
- Use `PascalCase` for classes

**Example:**
```python
from typing import Optional
import numpy as np

class PipelineConfig:
    """Configuration for processing pipeline."""

    def __init__(self, name: str, fps: int = 60) -> None:
        self.name = name
        self.fps = fps

    def validate(self) -> bool:
        """Validate configuration parameters."""
        return self.fps > 0 and len(self.name) > 0
```

**CRITICAL:** Python 3 Only
- ❌ Never use: `print "message"` (Python 2)
- ✅ Always use: `print("message")` (Python 3)
- Use f-strings: `f"Value: {value}"`
- Use type hints for function signatures

### Build System

- CMake is primary build system
- SCons maintained for compatibility
- Update both when adding source files
- Test builds on multiple platforms

## 🧪 Testing

### Unit Tests

Add tests for new modules:

```cpp
// test/test_image_processor.cpp
#include <gtest/gtest.h>
#include "ImageProcessor.h"

TEST(ImageProcessorTest, ProcessesFrameCorrectly) {
    ImageProcessor processor("test");
    cv::Mat input = cv::Mat::zeros(100, 100, CV_8UC3);
    cv::Mat output = processor.processFrame(input);
    EXPECT_FALSE(output.empty());
}
```

### Performance Tests

Benchmark critical code:

```cpp
// Measure FPS
auto start = std::chrono::high_resolution_clock::now();
// ... processing ...
auto end = std::chrono::high_resolution_clock::now();
auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
```

### Running Tests

```bash
# Build with tests
cmake -DBUILD_TESTS=ON ..
cmake --build .

# Run tests
ctest --output-on-failure
```

## 🎨 Adding New Modules

### Module Structure

1. Inherit from `moModule` base class
2. Implement required virtual methods
3. Support configuration via properties
4. Handle threading appropriately
5. Include error handling

### Example Module

```cpp
#include "moModule.h"

class moMyNewModule : public moModule {
public:
    moMyNewModule();
    virtual ~moMyNewModule();

    void update() override;
    void stop() override;

private:
    moDataStream* input_;
    moDataStream* output_;
};
```

### Registration

Register your module in `moFactory.cpp`:

```cpp
MODULE_DECLARE(MyNew);
```

## 🚀 ML/AI Features

### Adding ML Models

When adding ML capabilities:

1. **Support Core ML** (macOS primary)
2. **Provide ONNX** (cross-platform fallback)
3. **Optimize inference** (GPU acceleration)
4. **Handle model loading** (async, cached)
5. **Document requirements** (model format, input/output)

### Face Swapping Example

```cpp
class moFaceSwapModule : public moModule {
public:
    moFaceSwapModule();

    void setModel(const std::string& modelPath);
    void update() override;

private:
    std::unique_ptr<MLModel> model_;
    FaceDetector detector_;
    cv::Mat processSwap(const cv::Mat& source, const cv::Mat& target);
};
```

## 🍎 Apple Metal Integration

When adding Metal support:

```cpp
#ifdef __APPLE__
#include <Metal/Metal.h>
#include <MetalPerformanceShaders/MetalPerformanceShaders.h>

class MetalImageProcessor {
public:
    MetalImageProcessor();
    cv::Mat process(const cv::Mat& input);

private:
    id<MTLDevice> device_;
    id<MTLCommandQueue> commandQueue_;
};
#endif
```

## 📚 Documentation

### Code Documentation

Use Doxygen for C++:

```cpp
/**
 * @brief Processes an image frame with GPU acceleration
 *
 * @param input Input image in BGR format
 * @param useGPU Enable GPU acceleration (default: true)
 * @return Processed image
 * @throws std::runtime_error if GPU not available and useGPU=true
 */
cv::Mat processImage(const cv::Mat& input, bool useGPU = true);
```

Use docstrings for Python:

```python
def process_image(input: np.ndarray, use_gpu: bool = True) -> np.ndarray:
    """Process an image frame with GPU acceleration.

    Args:
        input: Input image in BGR format
        use_gpu: Enable GPU acceleration (default: True)

    Returns:
        Processed image

    Raises:
        RuntimeError: If GPU not available and use_gpu=True
    """
    pass
```

### Update Documentation

When adding features:
- Update `README` if user-facing
- Update `BUILD.md` if affecting build process
- Add examples in `docs/` directory
- Update this `CONTRIBUTING.md` if changing workflow

## 🔍 Code Review Process

### Before Submitting PR

- [ ] Code builds on your platform
- [ ] Tests pass (if applicable)
- [ ] Code follows style guidelines
- [ ] Python 3 compatibility verified
- [ ] Documentation updated
- [ ] Commit messages are clear
- [ ] No unnecessary files included

### PR Description Template

```markdown
## Description
Brief description of changes

## Type of Change
- [ ] Bug fix
- [ ] New feature
- [ ] Performance improvement
- [ ] Documentation update
- [ ] Refactoring

## Testing
Describe testing performed

## Performance Impact
Describe any performance implications

## Checklist
- [ ] Code follows style guidelines
- [ ] Python 3 compatible
- [ ] Documentation updated
- [ ] Tests added/updated
```

## 🐛 Bug Reports

Use GitHub Issues with:

1. **Clear title**: Describe the problem concisely
2. **Environment**: OS, Python version, OpenCV version
3. **Steps to reproduce**: Exact steps to trigger bug
4. **Expected behavior**: What should happen
5. **Actual behavior**: What actually happens
6. **Logs/errors**: Any error messages or logs

## 💡 Feature Requests

For new features:

1. **Use case**: Why is this needed?
2. **Proposed solution**: How should it work?
3. **Alternatives**: Other approaches considered?
4. **Performance**: Impact on real-time processing?

## 📋 Development Priorities

### High Priority
- Python 3 migration (ALL scripts)
- OpenCV 4.x upgrade
- Metal backend implementation
- Core ML integration
- Modern C++ refactoring

### Medium Priority
- Comprehensive test suite
- CI/CD pipeline
- Performance benchmarks
- Documentation improvements
- Example projects

## 📄 License

By contributing, you agree that your contributions will be licensed under the Q Public License as specified in the LICENSE file.
