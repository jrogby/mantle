# CMakeLists.txt for Movid
# Modern CMake build system for Movid

cmake_minimum_required(VERSION 3.20)
project(Movid VERSION 1.0 LANGUAGES CXX C OBJCXX)

# Enforce out-of-source builds
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR
        "In-source builds are not allowed. Please create a separate build directory:\n"
        "  mkdir build\n"
        "  cd build\n"
        "  cmake ..\n"
        "Or use the build script: ./build.sh --cmake"
    )
endif()

# Set C++ standard to modern C++17
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Set output directories
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# Build options
option(BUILD_DEBUG "Build with debug symbols" OFF)

# Set build type
if(BUILD_DEBUG)
    set(CMAKE_BUILD_TYPE Debug)
else()
    set(CMAKE_BUILD_TYPE Release)
endif()

# Find required packages
find_package(OpenCV 5 REQUIRED)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CJSON REQUIRED libcjson)
pkg_check_modules(LIBEVENT REQUIRED libevent)
pkg_check_modules(LIBLO REQUIRED liblo)
# Optional: ONNX Runtime (CoreML execution provider for the ONNX face modules)
pkg_check_modules(ONNXRUNTIME IMPORTED_TARGET libonnxruntime)

# Include directories
include_directories(
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/contrib
    ${CMAKE_SOURCE_DIR}/contrib/bitmap_munkres
    ${CMAKE_SOURCE_DIR}/contrib/libfidtrack
    ${CMAKE_SOURCE_DIR}/contrib/ptypes-2.1.1/include
    ${OpenCV_INCLUDE_DIRS}
    ${CJSON_INCLUDE_DIRS}
    ${LIBEVENT_INCLUDE_DIRS}
    ${LIBLO_INCLUDE_DIRS}
)

# Source files for libmovid
set(LIBMOVID_SOURCES
    src/moDaemon.cpp
    src/moDataGenericContainer.cpp
    src/moDataStream.cpp
    src/moFactory.cpp
    src/moLog.cpp
    src/moModule.cpp
    src/moOSC.cpp
    src/moPipeline.cpp
    src/moProperty.cpp
    src/moThread.cpp
    src/moUtils.cpp
    src/modules/moAmplifyModule.cpp
    src/modules/moBackgroundSubtractModule.cpp
    src/modules/moBinaryMaskModule.cpp
    src/modules/moBlobFinderModule.cpp
    src/modules/moCalibrationModule.cpp
    src/modules/moCameraModule.cpp
    src/modules/moCannyModule.cpp
    src/modules/moCombineModule.cpp
    src/modules/moDilateModule.cpp
    src/modules/moDistanceTransformModule.cpp
    src/modules/moDumpModule.cpp
    src/modules/moErodeModule.cpp
    src/modules/moEyeTrackerModule.cpp
    src/modules/moEyeTracker2Module.cpp
    src/modules/moFaceDetectorModule.cpp
    src/modules/moFaceUtils.cpp
    src/modules/moFaceTrackerBase.cpp
    src/modules/moMultiPersonTrackerModule.cpp
    src/modules/moFaceFxBase.cpp
    src/modules/moLaserEyesModule.cpp
    src/modules/moThermalScanModule.cpp
    src/modules/moNeonGazeModule.cpp
    src/modules/moFunhouseMirrorModule.cpp
    src/modules/moAsciiMirrorModule.cpp
    src/modules/moDisguiseModule.cpp
    src/modules/moGazeShooterModule.cpp
    src/modules/moParticleMirrorModule.cpp
    src/modules/moFaceRestoreModule.cpp
    src/modules/moFaceMaskModule.cpp
    src/modules/moOnnxModel.cpp
    src/modules/moFaceSwapModule.cpp
    src/modules/moEqualizeHistModule.cpp
    src/modules/moFiducialFinderModule.cpp
    src/modules/moFingerTipFinderModule.cpp
    src/modules/moGreedyBlobTrackerModule.cpp
    src/modules/moMunkresBlobTrackerModule.cpp
    src/modules/moAbstractBlobTrackerModule.cpp
    src/modules/moGrayScaleModule.cpp
    src/modules/moHighpassModule.cpp
    src/modules/moHsvModule.cpp
    src/modules/moHuObjectFinderModule.cpp
    src/modules/moImageDisplayModule.cpp
    src/modules/moVideoWriterModule.cpp
    src/modules/moWindowSize.mm
    src/modules/moImageFilterModule.cpp
    src/modules/moImageModule.cpp
    src/modules/moInvertModule.cpp
    src/modules/moJustifyModule.cpp
    src/modules/moMaskModule.cpp
    src/modules/moMirrorImageModule.cpp
    src/modules/moPeakFinderModule.cpp
    src/modules/moRoiModule.cpp
    src/modules/moSmoothModule.cpp
    src/modules/moThresholdModule.cpp
    src/modules/moTuioModule.cpp
    src/modules/moTuio2Module.cpp
    src/modules/moVideoModule.cpp
    src/modules/moYCrCbThresholdModule.cpp
    contrib/bitmap_munkres/match.c
)

# Source files for movid daemon
set(DAEMON_SOURCES
    src/movid.cpp
)

# Platform-specific sources
if(WIN32)
    list(APPEND DAEMON_SOURCES contrib/XgetOpt/XgetOpt.cxx)
    add_definitions(-DWIN32)
endif()

# Build libmovid library
add_library(libmovid STATIC ${LIBMOVID_SOURCES})
target_link_libraries(libmovid ${OpenCV_LIBS} ${CMAKE_THREAD_LIBS_INIT} ${LIBLO_LIBRARIES}
    ${CMAKE_SOURCE_DIR}/contrib/ptypes-2.1.1/lib/libptypes.a)
target_link_directories(libmovid PUBLIC ${LIBLO_LIBRARY_DIRS})

# Build movid executable
add_executable(movid ${DAEMON_SOURCES})
target_link_libraries(movid libmovid "-framework Cocoa" ${OpenCV_LIBS} ${CJSON_LIBRARIES} ${LIBEVENT_LIBRARIES})
target_link_directories(movid PRIVATE ${CJSON_LIBRARY_DIRS} ${LIBEVENT_LIBRARY_DIRS})

# Platform-specific linking
if(WIN32)
    target_link_libraries(movid ws2_32 user32)
endif()

# Installation rules
install(TARGETS movid DESTINATION bin)

# Print build configuration
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "OpenCV version: ${OpenCV_VERSION}")
message(STATUS "OpenCV libs: ${OpenCV_LIBS}")

if(ONNXRUNTIME_FOUND)
    message(STATUS "onnxruntime found: CoreML backend enabled")
    target_compile_definitions(libmovid PUBLIC HAVE_ONNXRUNTIME)
    target_link_libraries(libmovid PkgConfig::ONNXRUNTIME)
    set_target_properties(movid PROPERTIES BUILD_RPATH "${ONNXRUNTIME_LIBDIR}")
endif()
