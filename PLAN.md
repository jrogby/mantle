# MANTLE plan

- Living document: update status as work progresses; priorities may change.
- One short entry per item. Details, measurements and build order go in `docs/PLAN-<topic>.md`.
- Finished work: one line in [CHANGELOG.md](CHANGELOG.md), then remove it here.
- Work on `main` unless a separate branch is asked for.

## Now

### 1. Clean up unit tests
Status: Not started
- Remove tests that add nothing; never open windows (no `cv::imshow`).
- Add: headless runs of presets/fixtures, GPU kernels (NV12/x420 conversion, ToneMap curves,
  VR unwarp vs CPU), property/preset logic (show_if, model settings, preset → custom).
- A missing model or media file skips with a note, never fails.

### 2. Clean up the code base
Status: Not started
- Analyze the code base and agree interactively on what to clean up, then do it.

### 3. Categorize modules with base classes
Status: Not started
- Base classes by task (detection, face FX, filter, source, output) and by engine (CPU, GPU, ONNX).
- Merge simple modules (Erode, Dilate, Blur...) into one module with an operation setting.
- Feeds the UI (lists, icons) and the preset/module tags.

### 4. Tags for presets and modules
Status: Not started
- Tags such as face swap, face edit, 8k, vr, hdr; agree on them interactively, then a UI filter.

## Next

### 5. UI: redesign the web UI
Status: Not started
- Settings on the graph nodes (advanced in a side pane), coloured inputs/outputs, previews in their own hideable area.

### 6. Optimization
Status: Threading in progress; refcounted frames to check
- Threading: measure none / some / all threaded (fps, per-module ms, latency); change the default if needed.
- Refcounted frames: shallow copies instead of `clone()` (`ImageFilterModule::update()` still
  clones); first check that no module writes into its input.
- ML: quantization (CoreML fp16/int8, palettized weights), pruning, distillation.

### 7. Shader modules
Status: Not started
- Colour grading, LUTs, effects (from multigrid, NOT ReAdapt): multigrid V2 cycles, cone-beamed
  filtering, pyramids, multi-resolution.

### 8. VR face swap
Status: Paused (step 1 of 7 done) · [docs/PLAN-Swap-VR.md](docs/PLAN-Swap-VR.md)

## Later
- UI: native GUI
  - imgui node editor aslo used in multigrid project:
    - https://github.com/thedmd/imgui-node-editor
    - https://github.com/Nelarius/imnodes
  - https://github.com/zenustech/zeno
  - Nuklear - https://github.com/Immediate-Mode-UI/Nuklear
  - https://github.com/RANDOMFNP/GraphDB
  - https://github.com/ottolink-dev/GNodeGUI
  - https://github.com/paceholder/nodeeditor
  - https://github.com/Ax9D/pw-viz
  - Qt
  - Python: DearPyGui
- HDR: real iPhone HLG / Dolby Vision / HDR VR clips; 10-bit HDR recording · [docs/PLAN-HDR.md](docs/PLAN-HDR.md)
- Research on ML speed-ups with multigrid / cone-beamed / pyramid techniques.

## Done plans (details)
- HDR module · [docs/PLAN-HDR.md](docs/PLAN-HDR.md)
- Robust detection at hard angles + face editing · [docs/PLAN-Robust-detection.md](docs/PLAN-Robust-detection.md)
