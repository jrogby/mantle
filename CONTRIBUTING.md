# Contributing

Bug reports and patches are welcome. A few notes to make that easier.

## Before sending a change

- Build with `./build.sh` and check there are no new warnings.
- Run the integration tests: `./run.sh test`.
- If you touched a module, load one of the presets that uses it and check it
  still starts, runs and stops cleanly. Stop/start a few times — most crashes
  we have had were in teardown.

## Code style

Follow the code around you. The core still has the original Movid style
(tabs, `this->` everywhere, `mo` prefix on classes), and new code keeps it so
files don't end up half one style and half another.

- Modules log through `LOGM(level, ...)` and report problems with
  `setError()` rather than aborting.
- Put a short comment at the top of each module file saying what it does and
  how its inputs and outputs are meant to be connected.

## Writing a module

1. Add `src/modules/moYourModule.{h,cpp}`, deriving from `Module` (or
   `ImageFilterModule` for a simple image in → image out filter).
2. Use `MODULE_DECLARE(Name, "native", "One-line description")` and declare
   inputs, outputs and properties in the constructor.
3. Register it in `src/Factory.cpp` and add the source to `SConstruct` and
   `CMakeLists.txt`.
4. Add a one-liner and a group for it in `gui/html/js/modulegroups.js` so it
   shows up in the right place in the GUI.
5. Add a preset in `presets/` (name it `<topic>-<name>.txt`) if it is useful on its own.

Modules that use their own thread (`use_thread = true`) read input streams
from that thread. Always take the stream lock while reading, and copy what you
need before releasing it.

## Presets

Presets are plain pipeline files with a small header; see
[docs/PIPELINE_CONFIG.md](docs/PIPELINE_CONFIG.md).
