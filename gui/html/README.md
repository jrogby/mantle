# GUI

The browser interface for mantle. It is served by mantle itself at
<http://127.0.0.1:7500/> and talks to the same HTTP API you can use from
scripts.

Plain ES modules, no framework and no build step: edit a file and reload the
page.

## Using it

- Drag a module from the left sidebar onto the canvas. The sidebar is grouped
  by task and has a search box; fold it with the arrow when you need room.
- Connect modules by dragging from an output port to an input port.
- Click a module to edit its properties on the right. File properties can be
  typed, dropped from Finder, or picked with the browse button.
- The preview pane shows the live output of the selected module.
- *Presets* loads a ready-made pipeline; pick a category at the top.

### Video files: transport bar

A pipeline with a Video module (not a camera) gets a bar under the canvas:

| Control             | Key         | Does                                                                  |
|---------------------|-------------|-----------------------------------------------------------------------|
| Play / pause        | Space       | also starts the pipeline, and replays from the in point after the end |
| Step back / forward | ← / →       | one frame (Shift: one second); pauses first                           |
| To start / end      | Home / End  | to the in (out) point; again: the first (last) frame                  |
| Timeline            | click, drag | jump; the in → out range is shaded                                    |
| Time field          | type, Enter | `1:23.45` or `83.4` (seconds), `#2075` (frame)                        |
| In / Out            | I / O       | mark the shown frame; × clears both                                   |
| Rec                 |             | arms the pipeline's VideoWriter(s)                                    |

Seeks and steps are frame exact. With a range set, looping playback stays
inside it, so you can tune settings on a short part. Arm *Rec* and press play:
the in → out frames are recorded in order, every frame processed (like any
recording), and the recording stops at the out point. While it records, seeking
is locked. The range is saved with the pipeline (Video `in_frame` / `out_frame`).

## Files

| File                 | Contents                                           |
|----------------------|----------------------------------------------------|
| `js/app.js`          | startup, state, module list                        |
| `js/api.js`          | HTTP API wrapper                                   |
| `js/canvas.js`       | pipeline canvas, ports and connections             |
| `js/properties.js`   | property panel                                     |
| `js/filepicker.js`   | file drop and browse dialog                        |
| `js/modulegroups.js` | module groups and one-line descriptions            |
| `js/transport.js`    | transport bar for video files (seek, step, in/out) |
| `js/ui.js`           | dialogs, preview, sidebar                          |
| `css/style.css`      | all styling                                        |

When you add a module on the C++ side, give it a group and a one-liner in
`js/modulegroups.js`; otherwise it ends up in a catch-all group such as
*Other filters* with the first sentence of its server description.
