# GitHub Copilot Instructions for MANTLE

## Project Overview

MANTLE (Modular Open Vision Interaction Daemon) is a modern, high-performance computer vision framework designed for real-time image and video processing pipelines. The project is being actively modernized to leverage cutting-edge technologies and ML capabilities.

## Core Development Principles

### 1. Python 3 Only - No Python 2 Support
- **CRITICAL**: All Python code MUST be compatible with Python 3.8+
- Never use Python 2 syntax (e.g., `print` statements without parentheses)
- Use modern Python features: f-strings, type hints, async/await where appropriate
- Leverage Python 3.10+ features when beneficial (match statements, union types with `|`)

### 2. Modern C++ Standards
- Target C++17 as minimum, C++20 preferred
- Use modern C++ idioms: smart pointers, RAII, move semantics
- Prefer standard library over custom implementations
- Use `constexpr`, `auto`, and structured bindings appropriately

### 3. Performance and Optimization
- **Priority**: High-performance, real-time processing is critical
- Optimize for multi-core systems with proper threading
- Use SIMD instructions where applicable (SSE, AVX, NEON)
- Profile before optimizing, but write efficient code from the start
- Minimize memory allocations in hot paths
- Consider cache-friendly data structures

## Platform-Specific Development

### Apple Metal Framework Integration
- **Exclusive Focus**: MANTLE runs ONLY on Apple Silicon M3+ Macs
- Use Metal 3 features exclusively (mesh shaders, ray tracing, etc.)
- Leverage MetalFX for upscaling
- Metal-accelerated ML inference is standard, not optional
- Optimize aggressively for M3/M3 Pro/M3 Max/M3 Ultra/M4 architecture
- Use Neural Engine (16-core minimum on M3)
- Leverage unified memory architecture (minimum 8GB)
- Use hardware ray tracing acceleration

### Platform Support
- **Only Platform**: macOS on Apple Silicon M3 or newer
- **Minimum Requirements**:
  - Apple Silicon M3, M3 Pro, M3 Max, M3 Ultra, or M4+
  - macOS 13 (Ventura) or later (macOS 14+ recommended)
  - 8GB unified memory minimum (16GB+ recommended)
- **Not Supported**:
  - Intel Macs (completely removed)
  - M1/M2 chips (removed - M3+ only)
  - iOS/iPadOS (removed - macOS only)
  - Windows, Linux, BSD, and all other platforms
- All code assumes Apple Silicon M3+ environment
- Use Xcode 15+ for development
- No architecture checks needed - pure ARM64 code
- No cross-platform abstractions - Metal 3 native only

## Machine Learning Integration

### ML Framework Support
- **Primary**: Apple Core ML for macOS/iOS deployments
- **Secondary**: ONNX Runtime for cross-platform ML inference
- Support for PyTorch/TensorFlow model conversion to Core ML
- Efficient model loading and inference in real-time pipelines

### Face Swapping and Advanced Models
- Implement support for face detection, landmark detection, and face swapping
- Support modern face swap models (e.g., InsightFace, SimSwap architectures)
- Optimize for real-time processing (60+ FPS target)
- Provide both CPU and GPU-accelerated inference paths
- Consider privacy and ethical use in implementations

### Model Management
- Support dynamic model loading/unloading
- Implement model caching strategies
- Allow runtime model switching without pipeline restart
- Version models appropriately

## Architecture and Design Patterns

### Modular Pipeline Design
- Maintain the modular architecture - each module should be independent
- Use clear interfaces between modules
- Support dynamic pipeline construction and modification
- Enable hot-swapping of modules when possible

### Threading and Concurrency
- Support per-module threading as existing
- Use modern C++ threading primitives (std::thread, std::async)
- Implement thread pools for efficient resource management
- Avoid data races with proper synchronization
- Consider lock-free structures for high-performance paths

### Memory Management
- Use smart pointers (`std::unique_ptr`, `std::shared_ptr`)
- Implement object pooling for frequently allocated objects
- Consider zero-copy optimizations for large image buffers
- Profile memory usage and minimize fragmentation

## Code Quality Standards

### Documentation
- Use Doxygen-style comments for C++ code
- Use docstrings for Python code (Google or NumPy style)
- Document non-obvious design decisions
- Keep README and BUILD.md up-to-date
- Add examples for new modules and features

### Testing
- Write unit tests for new modules (use Google Test for C++)
- Add integration tests for pipeline combinations
- Test performance benchmarks for critical paths
- Validate cross-platform behavior

### Code Style
- C++: Follow Google C++ Style Guide with project-specific exceptions
- Python: Follow PEP 8, use Black formatter
- Use consistent naming conventions:
  - Classes: `PascalCase` (e.g., `ImageProcessingModule`)
  - Functions/methods: `camelCase` (e.g., `processFrame`)
  - Variables: `snake_case` for Python, `camelCase` for C++
  - Constants: `UPPER_SNAKE_CASE`

## Dependencies and Libraries

### Required
- OpenCV 4.x+ (modern features, remove OpenCV 2.x support)
- CMake 3.20+
- C++17 compatible compiler (GCC 9+, Clang 10+, MSVC 2019+)
- Python 3.8+

### Recommended
- Apple Metal/Core ML frameworks (macOS)
- ONNX Runtime
- libevent 2.x (upgrade from 1.4)
- Modern JSON library (consider nlohmann/json over cJSON)

### To Consider
- Vulkan for cross-platform GPU acceleration
- TensorRT for NVIDIA GPU optimization
- OpenVINO for Intel optimization

## Specific Module Development

### Image Processing Modules
- Use Metal exclusively for GPU acceleration (no fallbacks needed)
- Leverage Metal Performance Shaders for standard operations
- Optimize for Apple Silicon architecture
- Support HDR and wide color gamuts using Apple's native APIs

### Video Processing Modules
- Support modern codecs (H.265/HEVC, VP9, AV1)
- Hardware-accelerated encoding/decoding where possible
- Handle variable frame rates gracefully
- Support 4K and higher resolutions

### ML/AI Modules
- Face detection, recognition, and swapping (priority feature)
- Pose estimation
- Object detection and tracking
- Semantic segmentation
- Real-time style transfer
- Background removal/replacement
- **Pipeline Configuration**: ML models should be configurable via pipeline presets
- Support dynamic model loading and hot-swapping

### Pipeline Configuration
- **Key Functionality**: Simple, text-based pipeline configuration
- Support ML model parameters in pipeline presets
- Enable model path specification, input/output configuration
- Allow runtime parameter adjustment
- Example: `model=facenet.mlmodel`, `threshold=0.8`, `gpu=true`
- Support JSON and plain text formats for compatibility

### Communication Modules
- Modernize OSC/TUIO implementations
- Consider WebSocket support for web integration
- Add gRPC or REST API options
- Support modern protocols (HTTP/3, QUIC)

## Performance Targets

- **Real-time**: 60+ FPS for 1080p on modern hardware
- **Latency**: <16ms end-to-end for interactive applications
- **Startup**: <2 seconds for basic pipeline initialization
- **Memory**: Efficient usage, <1GB for typical pipelines
- **GPU Usage**: Maximize GPU utilization on available hardware

## Security and Privacy

- Validate all external inputs
- Sanitize user-provided pipeline configurations
- Consider privacy implications of face processing
- Document data handling and storage policies
- Support encrypted model loading if needed

## Migration and Modernization Tasks

### High Priority
1. Complete Python 3 migration in all scripts
2. Upgrade OpenCV to 4.x+
3. Implement Metal backend for macOS
4. Add Core ML integration
5. Modernize C++ codebase to C++17/20

### Medium Priority
1. Replace libevent 1.4 with libevent 2.x
2. Add comprehensive test suite
3. Improve build system (CMake as primary)
4. Update documentation
5. Add CI/CD pipeline

### Future Enhancements
1. Vulkan support for cross-platform GPU
2. WebGPU support for browser integration
3. Distributed pipeline processing
4. Cloud integration options
5. Mobile platform support (iOS/Android)

## Git Workflow

- Use descriptive commit messages
- Reference issues in commits when applicable
- Keep commits focused and atomic
- Use feature branches for significant changes
- Rebase before merging to keep history clean

## When Suggesting Code

1. **Always** check for Python 3 compatibility
2. Consider performance implications
3. Suggest Metal/GPU optimizations when relevant
4. Include error handling
5. Add appropriate logging/debugging support
6. Consider cross-platform compatibility
7. Suggest tests when adding new features
8. Update documentation as needed

## Common Pitfalls to Avoid

- ❌ Python 2 syntax or idioms
- ❌ Blocking operations in real-time pipelines
- ❌ Excessive memory allocations in hot paths
- ❌ Platform-specific code without fallbacks
- ❌ Hardcoded paths or configuration values
- ❌ Missing error handling
- ❌ Tight coupling between modules
- ❌ Ignoring thread safety in concurrent code

## Questions to Ask

When implementing new features, consider:
- Is this real-time capable?
- Can this leverage GPU acceleration?
- Is this cross-platform or does it need platform-specific variants?
- What's the memory footprint?
- How does this integrate with existing modules?
- What are the failure modes and how are they handled?
- Can this be tested automatically?

## Resources

- Main Documentation: `BUILD.md`, `README`
- Module Development: Check `src/modules/` for examples
- API Reference: Generate with Doxygen
- Core ML: https://developer.apple.com/documentation/coreml
- Metal: https://developer.apple.com/metal/

---

**Remember**: MANTLE is being modernized into a high-performance, ML-capable computer vision framework. Every change should move toward this goal while maintaining the modular, flexible architecture that makes MANTLE powerful.
