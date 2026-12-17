# MANTLE – instructions for Claude

## Git
- Commit after each completed step of a multi-step task.
- Do NOT add Claude as co-author: no `Co-Authored-By` trailer, no "Generated with Claude" lines in commits or PRs.
- `presets/slots/` holds user save slots: never commit them (ignored).

## Build / test
- Build: `scons` from repo root (serial; `-j8` can race in `ar`).
- Run headless: `./build/mantle -l pipeline.txt -P <port>`, stats at `/pipeline/stats`.

## Code style
- C++ code lives in `namespace mantle`, no `mo` prefix on files/classes; headers use `#pragma once`.
- Format: `./run.sh format` (clang-format, `.clang-format`). Lint: `./run.sh lint` (clang-tidy, `.clang-tidy`, uses `build/compile_commands.json` written by scons).
- Never format or lint `contrib/`.

## Presets
- Flat `presets/<topic>-<name>.txt` (basic, tracking, face, fx, swap, bench, record) with `# title:`, `# category:`, `# description:`, `# tags:` headers (tags: list in `tests/integration/test_presets.py`); `# source: camera, video` if the single source can be either.
- Test pipelines go in `tests/fixtures/`. Tests: `./run.sh test`.
