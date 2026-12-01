# Building Movid

This document describes how to build Movid on different platforms.

## Prerequisites

### macOS on Apple Silicon M3+ (ONLY Supported Platform)

**Hardware Requirements (STRICT):**
- **Required**: Mac with Apple Silicon M3, M3 Pro, M3 Max, M3 Ultra, or M4+
- **NOT Supported**: Intel Macs, M1, M2 chips
- **Memory**: 8GB unified memory minimum (16GB+ recommended for ML workloads)
- **Storage**: SSD with at least 10GB free space

**Software Requirements:**
- **macOS**: Version 13 (Ventura) minimum, macOS 14 (Sonoma) or later recommended
- **Xcode**: Version 15.0 or later with Command Line Tools
- **Homebrew**: Latest version
- **OpenCV**: 5.x (`brew install opencv`; needs contrib modules incl. `xobjdetect`)
- **Python**: 3.11+ (Python 2 is NOT supported)
- **SCons**: Build system (`brew install scons` or `pip install scons`)

**Apple Frameworks (automatically available on macOS 13+):**
- Metal 3 framework
- MetalKit framework
- Core ML framework
- MetalPerformanceShaders framework
- MetalFX framework (upscaling)
- Accelerate framework

### ❌ All Other Platforms NOT Supported
- ❌ **Intel Macs** - Completely removed, no support
- ❌ **M1/M2 Macs** - Removed to focus on Metal 3 features
- ❌ **iOS/iPadOS** - Not supported, macOS only
- ❌ **Windows, Linux, BSD** - Not supported

Movid exclusively targets Apple Silicon M3+ to maximize Metal 3 features including ray tracing, mesh shaders, and MetalFX.Movid supports multiple build systems:

1. **SCons** (Primary/Official) - Cross-platform build system
2. **CMake** (Alternative) - Popular alternative for those who prefer CMake
3. **Make** (Wrapper) - Convenience wrapper around SCons

## Quick Start

### Using the Makefile (Recommended)

The easiest way to build on macOS:

```bash
make              # Build in normal mode
make debug        # Build in debug mode
make clean        # Clean build artifacts
make install      # Install (requires sudo)
make help         # Show all available targets
```

### Using the Build Script

A convenience shell script is provided:

```bash
chmod +x build.sh
./build.sh              # Build using SCons (default)
./build.sh --debug      # Build in debug mode
./build.sh --clean      # Clean before building
./build.sh --cmake      # Use CMake instead
./build.sh --help       # Show help
```

The build will automatically detect macOS and enable all Apple frameworks.

### Using SCons Directly

```bash
scons                   # Build in normal mode
scons mode=debug        # Build in debug mode
scons --clean-contrib   # Clean and rebuild contrib libraries
scons -c                # Clean build artifacts
```

### Using CMake

CMake builds **MUST** use a separate build directory (enforced):

```bash
mkdir build && cd build
cmake ..                     # Configure
cmake --build .              # Build (creates build/bin/movid)
```

The binary will be at `build/bin/movid` with a convenience symlink at `./movid` in the project root.

For debug builds with CMake:
```bash
mkdir build && cd build
cmake -DBUILD_DEBUG=ON ..
cmake --build .
```

**Note**: In-source builds are blocked to keep the source tree clean.

## Building on macOS with Apple Silicon M3+

### Hardware Verification

Before building, verify your Mac meets the requirements:

```bash
# Check chip type
sysctl -n machdep.cpu.brand_string

# Check architecture (should be arm64)
uname -m

# Check macOS version
sw_vers -productVersion
```

**Required output:**
- Chip: Apple M3, M3 Pro, M3 Max, M3 Ultra, or M4+
- Architecture: arm64
- macOS: 13.0 or higher

### Step-by-Step Instructions

1. **Verify you have Apple Silicon M3+:**
   ```bash
   # This should show M3, M3 Pro, M3 Max, M3 Ultra, or M4
   system_profiler SPHardwareDataType | grep "Chip"
   ```

2. **Install Xcode 15+ Command Line Tools:**
   ```bash
   xcode-select --install
   ```

3. **Install Homebrew** (if not already installed):
   ```bash
   /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
   ```

4. **Install dependencies:**
   ```bash
   brew install scons opencv python@3.11
   ```

5. **Clone and build Movid:**
   ```bash
   git clone https://github.com/tito/Movid.git
   cd Movid
   make
   ```

6. **The build will automatically:**
   - Verify Apple Silicon M3+ hardware
   - Verify macOS 13+ version
   - Verify ARM64 architecture
   - Enable Metal 3 framework with ray tracing
   - Enable MetalKit framework
   - Enable Core ML framework
   - Enable MetalPerformanceShaders framework
   - Enable MetalFX framework
   - Enable Accelerate framework
   - Optimize specifically for M3+ architecture (`-mcpu=apple-m3`)
   - Target ARM64 architecture exclusively

### Apple Silicon M3+ Optimization

The build targets M3+ specifically with:
- Metal 3 ray tracing acceleration
- Metal 3 mesh shaders
- MetalFX upscaling
- 16-core Neural Engine utilization
- Unified memory optimizations
- Hardware ray tracing support

### Build Errors

If you get platform errors:
- **Intel Mac**: Not supported - you need an M3+ Mac
- **M1/M2 Mac**: Not supported - upgrade to M3+ for Metal 3 features
- **Old macOS**: Upgrade to macOS 13+ minimum (14+ recommended)

## ❌ Other Platforms Not Supported

**Intel Macs, M1/M2 Macs, iOS/iPadOS, Windows, Linux, BSD - NONE are supported.**

Movid exclusively targets Apple Silicon M3+ to:
- Maximize Metal 3 GPU features (ray tracing, mesh shaders)
- Use 16-core Neural Engine standard on M3
- Leverage unified memory architecture (8GB minimum)
- Achieve 120+ FPS real-time processing
- Eliminate architecture compatibility overhead
- Focus development on cutting-edge Apple Silicon features## Build Options

### SCons Options

- `mode=debug` - Build with debug symbols
- `mode=normal` - Build optimized (default)
- `--clean-contrib` - Force rebuild of contrib libraries
- `OPENCV_DIR=<path>` - Specify OpenCV directory (Windows)

### CMake Options

- `-DBUILD_DEBUG=ON` - Build with debug symbols
- `-DCMAKE_INSTALL_PREFIX=<path>` - Set installation prefix

## Environment Variables

### For Forcing 32-bit Build (Unix/Linux)
```bash
export CC="gcc -m32"
export CXX="g++ -m32"
scons
```

### For Custom Compilers
```bash
export CC=clang
export CXX=clang++
scons
```

## Troubleshooting

### Build Errors in Contrib Libraries
Try cleaning and rebuilding contrib:
```bash
make clean-contrib
# or
scons --clean-contrib
```

### SCons Not Found

Install SCons:
```bash
brew install scons            # macOS
```

## Running Movid

After building, run the daemon:
```bash
./movid
# or
make run
```
