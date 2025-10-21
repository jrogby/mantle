#!/bin/bash
# Build script for Movid
# This script provides a simple way to build Movid on Unix-like systems

set -e  # Exit on error

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Default values
BUILD_MODE="normal"
CLEAN_BUILD=false
USE_CMAKE=false

# Parse command line arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --debug)
            BUILD_MODE="debug"
            shift
            ;;
        --clean)
            CLEAN_BUILD=true
            shift
            ;;
        --cmake)
            USE_CMAKE=true
            shift
            ;;
        --help)
            echo "Movid Build Script"
            echo "Usage: $0 [options]"
            echo ""
            echo "Options:"
            echo "  --debug       Build in debug mode"
            echo "  --clean       Clean before building"
            echo "  --cmake       Use CMake instead of SCons"
            echo "  --help        Show this help message"
            exit 0
            ;;
        *)
            echo -e "${RED}Unknown option: $1${NC}"
            exit 1
            ;;
    esac
done

# Check for required tools
check_tool() {
    if ! command -v $1 &> /dev/null; then
        echo -e "${RED}Error: $1 is not installed${NC}"
        echo "Please install $1 and try again"
        exit 1
    fi
}

echo -e "${GREEN}Movid Build Script${NC}"
echo "=================="
echo ""

if [ "$USE_CMAKE" = true ]; then
    echo "Using CMake build system..."
    check_tool cmake

    # Create build directory
    mkdir -p build
    cd build

    if [ "$CLEAN_BUILD" = true ]; then
        echo -e "${YELLOW}Cleaning build directory...${NC}"
        rm -rf *
    fi

    # Configure
    CMAKE_FLAGS=""
    if [ "$BUILD_MODE" = "debug" ]; then
        CMAKE_FLAGS="-DBUILD_DEBUG=ON"
    fi

    echo "Configuring with CMake..."
    cmake .. $CMAKE_FLAGS

    # Build
    echo "Building..."
    cmake --build . -- -j$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)

    echo -e "${GREEN}Build complete!${NC}"
    echo "Binary location: build/movid"

else
    echo "Using SCons build system (default)..."
    check_tool scons

    if [ "$CLEAN_BUILD" = true ]; then
        echo -e "${YELLOW}Cleaning...${NC}"
        scons -c
    fi

    # Build with SCons
    echo "Building in $BUILD_MODE mode..."
    scons mode=$BUILD_MODE

    echo -e "${GREEN}Build complete!${NC}"
    echo "Binary location: ./movid"
fi

echo ""
echo "To run Movid, execute:"
if [ "$USE_CMAKE" = true ]; then
    echo "  ./build/movid"
else
    echo "  ./movid"
fi
