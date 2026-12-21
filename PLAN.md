# MANTLE plan

- Living document: update status as work progresses; priorities may change.
- One short entry per item. Details, measurements and build order go in `docs/PLAN-<topic>.md`.
- Finished work: one line in [CHANGELOG.md](CHANGELOG.md), then remove it here.
- Work on `main` unless a separate branch is asked for.

## Now

## Next

### Bugfix
- Due to issues with the pipeline start, pause/resume & stop buttons. These need some reworking.
- Confusing that "start" are available after pipeline has been started. So make it clear that is the control of the pipeline not to confuse with the video controls in the ui.
- Make so there is only a start/pause/resume button and a stop button.
- Move these buttons to the right of the top bar.
- Use fix sized and same for labels so that they dont jump around when text on buttons or labels in the top bar changes.

### 4. Optimization
Status: Threading in progress; refcounted frames to check
- Threading: measure none / some / all threaded (fps, per-module ms, latency); change the default if needed.
- Refcounted frames: shallow copies instead of `clone()` (`ImageFilterModule::update()` still
  clones); first check that no module writes into its input.
- ML: quantization (CoreML fp16/int8, palettized weights), pruning, distillation.
- From benchmarks some simple operations like blur are very slow, only 122 fps for 1920x1080 video.
- Main thread: modules without `use_thread` run there between API calls and window updates (a heavy
  module delays both); run them on a pipeline thread, keep only windows (AppKit) and API on main.
- ImageDisplay: shrink big frames (8K, upscales) to the window's pixels before drawing.

### 5. UI: redesign the web UI
Status: Not started
- Settings on the graph nodes (advanced in a side pane), coloured inputs/outputs, previews in their own hideable
  area (the Displays area for ImageDisplay `target` browser is a start).


### 6. Shader modules
Status: Not started
- Colour grading, LUTs, effects (from multigrid, NOT ReAdapt): multigrid V2 cycles, cone-beamed
  filtering, pyramids, multi-resolution.


### 7. VR face swap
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
- Gaussian avatars (PoCoRA `.gvrm`): loader + Metal splat renderer, pose from clip / head / body, stereo for VR · [docs/PLAN-Avatar.md](docs/PLAN-Avatar.md)


## Done plans (details)
- HDR module · [docs/PLAN-HDR.md](docs/PLAN-HDR.md)
- Robust detection at hard angles + face editing · [docs/PLAN-Robust-detection.md](docs/PLAN-Robust-detection.md)
