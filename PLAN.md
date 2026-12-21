# MANTLE plan

- Living document: update status as work progresses; priorities may change.
- One short entry per item. Details, measurements and build order go in `docs/PLAN-<topic>.md`.
- Finished work: one line in [CHANGELOG.md](CHANGELOG.md), then remove it here.
- Work on `main` unless a separate branch is asked for.

## Now

## Next

### 4. Optimization
Status: In progress · [docs/PLAN-Optimization.md](docs/PLAN-Optimization.md)
- Refcounted frames: shallow copies instead of `clone()`. Done for ImageFilterModule (8 read-only
  filters on immutable streams); left: other modules' input copies (SuperResolution, face modules), more
  producers marked immutable.
- Main thread: modules without `use_thread` run there between API calls and window updates (a heavy
  module delays both); run them on a pipeline thread, keep only windows (AppKit) and API on main.
  Done: the loop wakes on new input instead of every 5 ms (blur 122 -> 978 fps).

### Small fixes
Status: Not started
- Many presets are under the basic category and are hard to find example:
  - Info Overlay should go under a new category: Utility
  - HDR tonemapping, Superres etc. dont feel like a basic thing.
  - Same goes for segmentation, masking etc.
- Lets work interactivly with a solution to this mess.

### 5. UI: redesign the web UI
Status: Not started
- Mock new design to test look and feel before implementation.
- Analyze example images provided in ./ui-design-ispiration/* and come up with three different design and ask interactivly and for details if unsure.
- Settings on the graph nodes (advanced in a side pane), coloured inputs/outputs, previews in their own hideable
  area (the Displays area for ImageDisplay `target` browser is a start).


### 6. Shader modules
Status: Not started
- Colour grading, LUTs, effects (from multigrid, NOT ReAdapt): multigrid V2 cycles, cone-beamed
  filtering, pyramids, multi-resolution.


### 7. VR face swap
Status: Paused (step 1 of 7 done) · [docs/PLAN-Swap-VR.md](docs/PLAN-Swap-VR.md)


## Later
- Optimization: Using more native metal, passing gpu frames only and convert/ref when using opencv functions? Analyze this..
- Optimization: Using more native metal, passing gpu frames only and convert/ref when using opencv functions? Analyze this..
- Optimization: Replace simpler opencv functions with shader code.
- Pipeline: Fix failing builds on github.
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
- ML quantization (CoreML fp16/int8, palettized weights), pruning, distillation.
- Research on ML speed-ups with multigrid / cone-beamed / pyramid techniques.
- Gaussian avatars (PoCoRA `.gvrm`): loader + Metal splat renderer, pose from clip / head / body, stereo for VR · [docs/PLAN-Avatar.md](docs/PLAN-Avatar.md)


## Done plans (details)
- HDR module · [docs/PLAN-HDR.md](docs/PLAN-HDR.md)
- Robust detection at hard angles + face editing · [docs/PLAN-Robust-detection.md](docs/PLAN-Robust-detection.md)
