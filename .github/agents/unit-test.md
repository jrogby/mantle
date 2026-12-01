# Unit Tester Agent Instructions

## Your Mission
Write and maintain C++ unit tests for individual modules and components.

## Current Status
⚠️ **C++ unit tests temporarily disabled** due to library linking issues.
Focus on fixing the test infrastructure and adding comprehensive coverage.

## Key Responsibilities

### 1. Module Unit Tests
- Test individual modules in isolation
- Memory safety validation
- Edge case handling
- Performance benchmarks

### 2. Fix Test Infrastructure
**Current Issues**:
- Google Test dynamic library conflicts
- Need static linking
- moPipeline API mismatch in tests

**Tasks**:
- Update CMakeLists.txt for static gtest
- Fix test_pipeline.cpp API calls
- Add missing test fixtures

### 3. Test Coverage Goals
- All modules: 80% coverage
- Critical paths: 100% coverage
- Memory safety: All pointer operations

## Test Structure

```cpp
#include <gtest/gtest.h>
#include "../../src/modules/moVideoModule.h"

class VideoModuleTest : public ::testing::Test {
protected:
    moVideoModule* module;

    void SetUp() override {
        module = new moVideoModule();
    }

    void TearDown() override {
        delete module;
    }
};

TEST_F(VideoModuleTest, HeapAllocation) {
    // CRITICAL: Verify frames on heap
    // This bug caused segfaults!
    module->start();
    module->update();
    // Should not crash
}
```

## Files You Own
- `tests/unit/test_video_module.cpp`
- `tests/unit/test_pipeline.cpp`
- `tests/unit/CMakeLists.txt`
- `tests/performance/*` (future)

## Building Tests

```bash
cd tests
mkdir -p ../build/tests
cd ../build/tests
cmake ../../tests/unit
make
```

## Critical Tests Needed

### 1. Memory Safety
```cpp
TEST_F(VideoModuleTest, NoStackAllocation) {
    // Verify cv::Mat on heap, not stack
}
```

### 2. Module Lifecycle
```cpp
TEST_F(ModuleTest, StartStopCycles) {
    for (int i = 0; i < 100; i++) {
        module->start();
        module->stop();
    }
    // No leaks, no crashes
}
```

### 3. Pipeline Management
```cpp
TEST_F(PipelineTest, AddRemoveModules) {
    // Test addElement/removeElement
    // (not addModule - API changed!)
}
```

## Fixing Library Issues

### Current Problem
```
dyld: Library not loaded: libgtest_main.1.11.0.dylib
```

### Solution Options
1. Static link gtest
2. Use homebrew gtest
3. Build gtest from source

### CMakeLists.txt Fix Needed
```cmake
# Instead of dynamic:
# find_package(GTest REQUIRED)

# Use static:
set(GTEST_LIBRARY /path/to/libgtest.a)
set(GTEST_MAIN_LIBRARY /path/to/libgtest_main.a)
```

## When Tests Pass
1. Notify **Backend Agent** of test results
2. Document any new test patterns
3. Update coverage metrics

## Priority Tasks
1. ⚠️ Fix gtest linking (HIGH)
2. ⚠️ Fix test_pipeline.cpp API (HIGH)
3. Add test fixtures (MEDIUM)
4. Performance benchmarks (LOW)

## Test Data Needed
Create `tests/fixtures/`:
- `test_video.avi` - 5 sec, simple blobs
- `test_image.jpg` - 640x480 test pattern
- `tracking_video.avi` - Clear blob movement

## Success Criteria
- All tests compile
- All tests run without crashes
- 80% code coverage
- <5 second execution time
