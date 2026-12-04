#!/usr/bin/env bash
# Movid runner: build (if needed) and start, or run tests. Python via uv.
set -euo pipefail
cd "$(dirname "$0")"

BIN=./build/movid
PORT="${MOVID_PORT:-7500}"

usage() {
    cat <<USAGE
Usage: ./run.sh [command]

  run       Build if needed, then start Movid (default)
  build     Build with SCons (pass --clean / --debug through)
  rebuild   Clean + build
  test      Build if needed, run Python integration tests via uv
  sync      Install Python deps (uv sync)
  help      Show this help

Env: MOVID_PORT (default 7500)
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

cmd="${1:-run}"; shift || true
case "$cmd" in
    run)
        ensure_built
        echo "▶ Movid starting — GUI: http://127.0.0.1:${PORT}/"
        exec "$BIN" "$@"
        ;;
    build)   build "$@" ;;
    rebuild) build --clean "$@" ;;
    test)
        ensure_built
        sync_py
        uv run python tests/integration/test_api.py "$@" \
            && uv run python tests/integration/test_tracking_pipeline.py "$@"
        ;;
    sync)    sync_py ;;
    help|-h|--help) usage ;;
    *) echo "Unknown command: $cmd"; usage; exit 1 ;;
esac
