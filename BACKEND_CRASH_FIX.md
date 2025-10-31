# Backend Crash Prevention for Video Module

## Issue
The Movid backend crashes when:
1. A Video module is created without a valid filename
2. The pipeline is started
3. The `update()` method is called on a Video module where the file failed to load

## Root Cause
In `src/modules/moVideoModule.cpp`:

```cpp
void moVideoModule::start() {
    // ...
    this->video = new cv::VideoCapture(filename);
    if (!this->video->isOpened()) {
        LOGM(MO_ERROR, "could not load video: " << filename);
        delete this->video;
        this->video = NULL;  // ← Sets video to NULL
        return;
    }
    // ...
}

void moVideoModule::update() {
    cv::Mat frame;
    if (this->video->read(frame) && !frame.empty()) {  // ← CRASH! this->video is NULL
        this->stream->push(&frame);
    }
    // ...
}
```

When the video file doesn't exist or is invalid:
- `start()` sets `this->video = NULL` and returns
- But the module remains in the pipeline
- `update()` is called and tries to dereference `NULL` pointer → **CRASH**

## Solution

### Option 1: Guard in update() method
```cpp
void moVideoModule::update() {
    // Add NULL check
    if (this->video == NULL) {
        LOGM(MO_WARNING, "video is not opened, skipping update");
        return;
    }

    cv::Mat frame;
    if (this->video->read(frame) && !frame.empty()) {
        this->stream->push(&frame);
    }
    // ... rest of method
}
```

### Option 2: Set error state and prevent start
```cpp
void moVideoModule::start() {
    assert( this->video == NULL );
    LOGM(MO_TRACE, "start video");

    std::string filename = this->property("filename").asString();
    if (filename.empty()) {
        LOGM(MO_ERROR, "filename property is empty, cannot start video module");
        this->setError("No filename specified");
        return;
    }

    this->video = new cv::VideoCapture(filename.c_str());
    if (!this->video->isOpened()) {
        LOGM(MO_ERROR, "could not load video: " << filename);
        delete this->video;
        this->video = NULL;
        this->setError("Could not open video file: " + filename);
        return;
    }
    // ...
}
```

### Option 3: Validate before pipeline start
In `moPipeline.cpp`, add validation before starting:
```cpp
bool moPipeline::start() {
    // Validate all modules before starting
    for (auto& module : this->modules) {
        if (!module->validate()) {
            LOGM(MO_ERROR, "Module " << module->getName() << " validation failed");
            return false;
        }
    }
    // ... rest of start logic
}
```

## Same Issue Affects
- `moImageModule` - crashes if image file doesn't exist
- `moCameraModule` - may crash if camera index is invalid
- Any module that loads external resources

## Recommended Fix
**Use Option 1** (guard in update()) because:
1. It's the simplest and safest fix
2. Prevents crashes without changing module behavior
3. Can be applied consistently to all resource-loading modules
4. Doesn't require new error handling infrastructure

Add the NULL check to:
- `src/modules/moVideoModule.cpp::update()`
- `src/modules/moImageModule.cpp::update()`
- Any other modules that dereference potentially NULL pointers

## GUI Safeguards Added
The GUI now includes:
1. **Validation before start**: Warns user about modules with missing/invalid file paths
2. **Default values**: Auto-sets safe defaults when creating Video/Image/Camera modules
3. **Visual warnings**: Property editor shows warnings for empty required fields
4. **Stop before delete**: Prompts to stop pipeline before deleting modules to prevent crashes

These are safety measures but **do not prevent backend crashes** - the C++ code must be fixed.
