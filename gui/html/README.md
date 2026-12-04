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

## Files

| File                  | Contents                                            |
|-----------------------|-----------------------------------------------------|
| `js/app.js`           | startup, state, module list                         |
| `js/api.js`           | HTTP API wrapper                                    |
| `js/canvas.js`        | pipeline canvas, ports and connections              |
| `js/properties.js`    | property panel                                      |
| `js/filepicker.js`    | file drop and browse dialog                         |
| `js/modulegroups.js`  | module groups and one-line descriptions             |
| `js/ui.js`            | dialogs, preview, sidebar                           |
| `css/style.css`       | all styling                                         |

When you add a module on the C++ side, give it a group and a one-liner in
`js/modulegroups.js`; otherwise it ends up in a catch-all group such as
*Other filters* with the first sentence of its server description.
