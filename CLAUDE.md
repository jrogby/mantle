# Movid – instructions for Claude

## Git
- Commit after each completed step of a multi-step task.
- Do NOT add Claude as co-author: no `Co-Authored-By` trailer, no "Generated with Claude" lines in commits or PRs.
- `presets/slots/` holds user save slots: never commit them (ignored).

## Build / test
- Build: `scons` from repo root (serial; `-j8` can race in `ar`).
- Run headless: `./build/movid -l pipeline.txt -P <port>`, stats at `/pipeline/stats`.
