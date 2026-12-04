#!/bin/bash
# MANTLE Build & Test Script - Idiot-proof edition

set -e

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

BUILD_MODE="normal"
CLEAN_BUILD=false
RUN_TESTS=false

while [[ $# -gt 0 ]]; do
    case $1 in
        --debug) BUILD_MODE="debug"; shift ;;
        --clean) CLEAN_BUILD=true; shift ;;
        --test) RUN_TESTS=true; shift ;;
        --help|-h)
            echo "MANTLE Build Script"
            echo "Usage: ./build.sh [--clean] [--debug] [--test] [--help]"
            echo ""
            echo "  --clean   Clean before building"
            echo "  --debug   Build in debug mode"
            echo "  --test    Run tests after build"
            echo "  --help    Show this help"
            exit 0
            ;;
        *) echo -e "${RED}Unknown: $1${NC}"; exit 1 ;;
    esac
done

echo -e "${BLUE}═══════════════════════════════════${NC}"
echo -e "${BLUE}  MANTLE Build System${NC}"
echo -e "${BLUE}═══════════════════════════════════${NC}"

[ ! -f "SConstruct" ] && echo -e "${RED}✗ Run from MANTLE root${NC}" && exit 1

command -v scons >/dev/null || { echo -e "${RED}✗ SCons not found${NC}"; exit 1; }

if [ "$CLEAN_BUILD" = true ]; then
    echo -e "${YELLOW}Cleaning...${NC}"
    scons -c >/dev/null 2>&1 || true
    rm -rf build/ .sconsign.dblite 2>/dev/null || true
fi

echo -e "${YELLOW}Building ($BUILD_MODE mode)...${NC}"
if scons mode=$BUILD_MODE; then
    echo -e "${GREEN}✓ Build complete!${NC}"
    [ ! -x "./build/mantle" ] && chmod +x ./build/mantle
else
    echo -e "${RED}✗ Build failed${NC}"
    exit 1
fi

if [ "$RUN_TESTS" = true ]; then
    echo -e "${YELLOW}Running tests...${NC}"
    command -v uv >/dev/null || { echo -e "${RED}✗ uv not found (brew install uv)${NC}"; exit 1; }
    uv run python tests/integration/test_api.py \
        && uv run python tests/integration/test_tracking_pipeline.py
fi

echo ""
echo -e "${GREEN}Run: ./build/mantle${NC}"
echo -e "${GREEN}GUI: http://127.0.0.1:7500/${NC}"
