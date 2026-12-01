# Movid

Modern, high-performance computer vision framework for Apple Silicon.

## Quick Start

```bash
# Build
make

# Run
./movid

# GUI
open http://127.0.0.1:7500/gui/index.html

# Test
cd tests && make integration
```

## Platform
- **Supported**: Apple Silicon M3+, macOS 13+
- **Not Supported**: Intel Macs, M1/M2, Windows, Linux

## Architecture

### Core (C++)
- **Modules**: Video, image processing, tracking, ML
- **Pipeline**: Connect modules, manage data flow
- **Threading**: Per-module thread support
- **GPU**: Metal 3 accelerated

### GUI (Web)
- Pure ES6 modules, no build tools
- Dark theme, professional SVG icons
- Real-time pipeline visualization
- HTTP API at port 7500

### Tests (Python + C++)
- Integration tests: Fully automated
- Unit tests: In progress
- Run: `cd tests && make integration`

## Directory Structure

```
movid                   # Daemon binary (symlink to build/bin/movid)
libmovid.a              # Static library (symlink to build/lib/libmovid.a)
build/                  # Build directory (CMake/SCons output)
  bin/                  # Compiled binaries
  lib/                  # Compiled libraries
src/                    # C++ core
  modules/              # All processing modules
  moModule.*            # Module base class
  moPipeline.*          # Pipeline management
gui/html/               # Web GUI
  js/                   # ES6 modules
  css/                  # Dark theme
tests/                  # Automated tests
  integration/          # Python API tests
  unit/                 # C++ unit tests
presets/slots/          # Pipeline presets
.github/agents/         # Agent team structure
```

## Development

### Agent Team
- **Backend**: C++ core, modules, pipeline
- **Frontend**: Web GUI, canvas, API integration
- **Integration Tester**: API validation, workflows
- **Unit Tester**: Module tests, benchmarks

See `.github/agents/README.md` for details.

### Building
```bash
make                    # Build all
make clean              # Clean build
```

### Testing
```bash
cd tests
make integration        # All integration tests
python3 integration/test_api.py  # API tests only
```

### Adding Modules
1. Create `src/modules/moYourModule.cpp`
2. Inherit from `moModule`
3. Implement `update()` method
4. Register in factory
5. Add tests

## Critical Rules

### Memory Management
```cpp
// ✅ Heap allocate cv::Mat
cv::Mat *frame = new cv::Mat();
stream->push(frame);

// ❌ Never stack allocate!
cv::Mat frame;
stream->push(&frame);  // CRASH!
```

### API Endpoints
- `GET /factory/list` - Available modules
- `GET /pipeline/create?objectname=Video` - Create module
- `GET /pipeline/connect?...` - Connect modules
- `GET /pipeline/start` - Start pipeline
- `GET /pipeline/stop` - Stop pipeline

## Dependencies
- OpenCV 5.x (incl. contrib: `xobjdetect` for the EyeTracker cascades)
- Apple Metal 3
- ptypes (threading)
- Python 3.8+ (tests)

## License
See LICENSE file

## Links
- Build Instructions: `BUILD.md`
- Contributing: `CONTRIBUTING.md`
- Platform Notes: `PLATFORM_CHANGES.md`
