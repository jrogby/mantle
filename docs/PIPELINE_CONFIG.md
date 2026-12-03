# Pipeline files

A pipeline is a plain text file with one command per line. The presets in
`presets/camera/` are all written this way, and the GUI's *Save* produces the
same format, so the easiest way to learn it is to open a preset next to this
page.

## Commands

```
pipeline create <Module> <id>
pipeline set <id> <property> <value>
pipeline connect <from-id> <output-index> <to-id> <input-index>
config delay <ms>
```

- **create** adds a module of type `<Module>` (as listed by the GUI or
  `movid -i <Module>`) and gives it an id used by the other commands.
- **set** sets a property. The value is the rest of the line; put it in
  double quotes if it has leading or trailing spaces, or to pass an empty
  string (`""`).
- **connect** feeds output `<output-index>` of one module into input
  `<input-index>` of another. Indices start at 0. `movid -i <Module>` lists
  a module's inputs and outputs with their indices.
- **config delay** sets the main loop's sleep between updates, in
  milliseconds.

Lines starting with `#` are comments.

## Example

Camera → grayscale → threshold → window:

```
pipeline create Camera cam
pipeline create GrayScale gray
pipeline create Threshold thr
pipeline create ImageDisplay out

pipeline connect cam 0 gray 0
pipeline connect gray 0 thr 0
pipeline connect thr 0 out 0

pipeline set cam scale 50%
pipeline set thr threshold 120
pipeline set out name "Threshold"
```

Run it with `./build/movid -l my-pipeline.txt`, or load it from the GUI.

## Preset header

Files in `presets/camera/` start with a few special comments that the GUI
reads for the preset dialog:

```
# title: Face swap (image source)
# category: Face swap
# description: Puts the face from 'source_image' on everyone in view.
```

`category` decides which tab the preset is listed under; presets without one
end up under *Other*. The number in the file name only sets the order.

## Things worth knowing

- **Face pipelines.** `FaceDetector` outputs the face list (1) and a clean
  copy of the frame (2). Most face modules take both: connect `faces 2` to
  their image input and `faces 1` to their faces input. See the presets in the
  *Face detection* and *Face swap* categories for the usual wiring.
- **Threads.** Heavy modules (face detector, face models) run on their own
  thread by default (`use_thread`). The pipeline keeps going while they work
  and they use the newest frame when they are ready.
- **Speed.** Setting `scale` to `50%` or `25%` on the input module is the
  cheapest way to make a slow pipeline faster.
- **File paths** are relative to the directory movid was started from
  (normally the project root).
- **Recording.** Add a `VideoWriter` next to your `ImageDisplay`. With a video
  file as the source, the recording gets the source's sound and no frames
  are dropped.
