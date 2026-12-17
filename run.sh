#!/usr/bin/env bash
# MANTLE runner: build (if needed) and start, or run tests. Python via uv.
set -euo pipefail
cd "$(dirname "$0")"

BIN=./build/mantle
PORT="${MANTLE_PORT:-7500}"

usage() {
    cat <<USAGE
Usage: ./run.sh [command]

  start     Build if needed, then start MANTLE (default)
  build     Build with SCons (pass --clean / --debug through)
  rebuild   Clean + build
  test      Build, run the unit tests, then the integration tests (pytest via uv;
            arguments go to pytest, e.g. ./run.sh test -k basic)
  sync      Install Python deps (uv sync)
  format    clang-format src/ and tests/unit/
  lint      clang-tidy over src/ (uses build/compile_commands.json)
  help      Show this help

Env: MANTLE_PORT (default 7500)
USAGE
}

need() { command -v "$1" >/dev/null || { echo "✗ '$1' not found. $2"; exit 1; }; }

build() {
    need scons "Install: brew install scons"
    ./build.sh "$@"
}

ensure_built() { [ -x "$BIN" ] || build; }

sync_py() {
    need uv "Install: brew install uv  (or curl -LsSf https://astral.sh/uv/install.sh | sh)"
    uv sync --quiet
}

cmd="${1:-start}"; shift || true
case "$cmd" in
    start)
        ensure_built
        echo "▶ MANTLE starting — GUI: http://127.0.0.1:${PORT}/"
        exec "$BIN" -P "$PORT" "$@"
        ;;
    build)   build "$@" ;;
    rebuild) build --clean "$@" ;;
    test)
        need scons "Install: brew install scons"
        scons -Q build/mantle build/mantle-tests
        sync_py
        ./build/mantle-tests
        uv run pytest "$@"
        ;;
    sync)    sync_py ;;
    format)
        CF=$(command -v clang-format || echo /opt/homebrew/opt/llvm/bin/clang-format)
        find src tests/unit \( -name '*.cpp' -o -name '*.h' -o -name '*.mm' \) -print0 | xargs -0 "$CF" -i
        ;;
    lint)
        ensure_built
        CT=$(command -v clang-tidy || echo /opt/homebrew/opt/llvm/bin/clang-tidy)
        find src -name '*.cpp' -print0 | xargs -0 -n 8 -P 8 "$CT" -p build --quiet \
            --extra-arg=-isysroot --extra-arg="$(xcrun --show-sdk-path)" "$@"
        ;;
    help|-h|--help) usage ;;
    *) echo "Unknown command: $cmd"; usage; exit 1 ;;
esac
