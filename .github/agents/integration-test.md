# Integration Tester Agent Instructions

## Your Mission
Validate MANTLE through automated tests: GPU kernels, settings, the HTTP API, every preset.

Read [tests/README.md](../../tests/README.md) for what exists and how to run it.

## Rules
- Run everything with `./run.sh test`; one part with `./run.sh test -k <name>`.
- Never open a window or the camera: run pipelines through `headless()` in
  `tests/integration/mantle.py`.
- A missing model or media file skips the test with a note, never fails it.
- Wait for a condition (`Mantle.wait`), never for a fixed time.
- Compare GPU results with an independent reference (a standard, CPU maths), not
  with a copy of the kernel.
- A new preset is tested automatically; a new Metal kernel needs a unit test.
