# Building

movid-v2 builds on macOS on Apple silicon. Other platforms are not supported.

## Dependencies

```sh
xcode-select --install
brew install opencv scons pkg-config
```

Optional:

| Package       | Used for                                                    |
|---------------|-------------------------------------------------------------|
| `onnxruntime` | Runs the face models on CoreML (Neural Engine / GPU). Without it they run on OpenCV dnn, on the CPU. |
| `ffmpeg`      | `VideoWriter` with the VideoToolbox encoders, and copying sound into recordings. |
| `uv`          | Python integration tests.                                    |

OpenCV must be found by `pkg-config opencv5`. The Homebrew build includes the
contrib modules (`xobjdetect` is needed by the eye trackers).

## Build

```sh
./build.sh            # release build
./build.sh --debug    # debug symbols
./build.sh --clean    # clean first
```

The binary ends up in `build/movid`. `./run.sh` builds if needed and starts it.

`./build.sh` calls SCons. There is also a `CMakeLists.txt` for those who prefer
CMake or want IDE integration; it needs an out-of-source build directory:

```sh
cmake -S . -B build/cmake && cmake --build build/cmake
```

When you add a module, add its `.cpp` to both `SConstruct` and
`CMakeLists.txt`, and register it in `src/moFactory.cpp`.

## Models

The ONNX face models are too large for git. Fetch them with:

```sh
./download-models.sh            # everything
./download-models.sh swap       # only files matching "swap"
```

Existing files with the right size are skipped. `face_mask_occluder.onnx`
(used by `FaceMask` in occluder mode) has no public download and has to be
copied into `data/models/` by hand.

## Running

```
./build/movid [options]

  -l, --pipeline <file>   load a pipeline file at start
  -P, --port <port>       HTTP port (default 7500)
  -n, --no_http           no web server
  -g, --guidir <dir>      serve the GUI from another directory
  -t, --test              stop on the first error
  -i, --info <module>     print a module's inputs, outputs and properties
```

The GUI is at <http://127.0.0.1:7500/>. The server only listens on localhost.
