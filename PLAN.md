# MANTLE plan

- Living document: update status as work progresses; priorities may change.
- One short entry per item. Details, measurements and build order go in `docs/PLAN-<topic>.md`.
- Finished work: one line in [CHANGELOG.md](CHANGELOG.md), then remove it here.
- Work on `main` unless a separate branch is asked for.

## PRIO
- Prepare a script so that screenshots from latest UI can be extracted and included in the README.md for publishing on github.

## Now

### 0. Bugs
- Superres windows for some models get black borders when showed with the displaymodule, can be fixed by resizing the window - ask
- Some superres models dont accept resolution of test video: Meridian_UHD4k5994_HDR_P3PQ-cut.mp4

### 2. Categorize modules with base classes
Status: Classification done (`MODULE_CLASSIFY`, GUI badges + tag filter); base classes left
- Shared base classes per engine (ONNX model load/session, GPU) and source/output where code is
  duplicated; only where it removes code.

### 2.1 Add target options to display module
- Make optional to output in the app browser window and not by a separate window.

## Next

### 4. UI: redesign the web UI
Status: Not started
- Settings on the graph nodes (advanced in a side pane), coloured inputs/outputs, previews in their own hideable area.

### 5. Optimization
Status: Threading in progress; refcounted frames to check
- Threading: measure none / some / all threaded (fps, per-module ms, latency); change the default if needed.
- Refcounted frames: shallow copies instead of `clone()` (`ImageFilterModule::update()` still
  clones); first check that no module writes into its input.
- ML: quantization (CoreML fp16/int8, palettized weights), pruning, distillation.


### 6. Shader modules
Status: Not started
- Colour grading, LUTs, effects (from multigrid, NOT ReAdapt): multigrid V2 cycles, cone-beamed
  filtering, pyramids, multi-resolution.


### 7. VR face swap
Status: Paused (step 1 of 7 done) · [docs/PLAN-Swap-VR.md](docs/PLAN-Swap-VR.md)


### 8. Gaussian avatars (PoCoRA `.gvrm`)
Status: Not started · [docs/PLAN-Avatar.md](docs/PLAN-Avatar.md)
- `.gvrm` loader + Metal splat renderer module; pose from clip, head pose, later full-body pose; stereo for VR.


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
