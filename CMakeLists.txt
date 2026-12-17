# CMakeLists.txt for MANTLE
# Modern CMake build system for MANTLE

cmake_minimum_required(VERSION 3.20)
project(MANTLE VERSION 1.0 LANGUAGES CXX C OBJCXX)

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

# Source files for libmantle
set(LIBMANTLE_SOURCES
    src/Daemon.cpp
    src/DataGenericContainer.cpp
    src/DataStream.cpp
    src/Factory.cpp
    src/Log.cpp
    src/Module.cpp
    src/OSC.cpp
    src/Pipeline.cpp
    src/Property.cpp
    src/Thread.cpp
    src/Utils.cpp
    src/modules/AmplifyModule.cpp
    src/modules/BackgroundSubtractModule.cpp
    src/modules/BinaryMaskModule.cpp
    src/modules/BlobFinderModule.cpp
    src/modules/CalibrationModule.cpp
    src/modules/CameraModule.cpp
    src/modules/CannyModule.cpp
    src/modules/CombineModule.cpp
    src/modules/DilateModule.cpp
    src/modules/DistanceTransformModule.cpp
    src/modules/DumpModule.cpp
    src/modules/ErodeModule.cpp
    src/modules/EyeTrackerModule.cpp
    src/modules/EyeTracker2Module.cpp
    src/modules/FaceDetectorModule.cpp
    src/modules/FaceUtils.cpp
    src/modules/FaceTrackerBase.cpp
    src/modules/MultiPersonTrackerModule.cpp
    src/modules/FaceFxBase.cpp
    src/modules/LaserEyesModule.cpp
    src/modules/ThermalScanModule.cpp
    src/modules/NeonGazeModule.cpp
    src/modules/FunhouseMirrorModule.cpp
    src/modules/AsciiMirrorModule.cpp
    src/modules/DisguiseModule.cpp
    src/modules/GazeShooterModule.cpp
    src/modules/ParticleMirrorModule.cpp
    src/modules/FaceRestoreModule.cpp
    src/modules/FaceAgeModule.cpp
    src/modules/FaceEditModule.cpp
    src/modules/SuperResolutionModule.cpp
    src/modules/ToneMapModule.cpp
    src/modules/FaceMaskModule.cpp
    src/modules/OnnxModel.cpp
    src/modules/FaceSwapModule.cpp
    src/modules/FaceAnalysisBase.cpp
    src/modules/FaceLandmarksModule.cpp
    src/modules/HeadPoseModule.cpp
    src/modules/EqualizeHistModule.cpp
    src/modules/FiducialFinderModule.cpp
    src/modules/FingerTipFinderModule.cpp
    src/modules/GreedyBlobTrackerModule.cpp
    src/modules/MunkresBlobTrackerModule.cpp
    src/modules/AbstractBlobTrackerModule.cpp
    src/modules/GrayScaleModule.cpp
    src/modules/HighpassModule.cpp
    src/modules/HsvModule.cpp
    src/modules/HuObjectFinderModule.cpp
    src/modules/ImageDisplayModule.cpp
    src/modules/VideoWriterModule.cpp
    src/modules/WindowSize.mm
    src/modules/VtSuperRes.mm
    src/modules/ToneMapGpu.mm
    src/modules/ImageFilterModule.cpp
    src/modules/ImageModule.cpp
    src/modules/InvertModule.cpp
    src/modules/JustifyModule.cpp
    src/modules/MaskModule.cpp
    src/modules/MirrorImageModule.cpp
    src/modules/PeakFinderModule.cpp
    src/modules/RoiModule.cpp
    src/modules/SmoothModule.cpp
    src/modules/ThresholdModule.cpp
    src/modules/TuioModule.cpp
    src/modules/Tuio2Module.cpp
    src/modules/VideoModule.cpp
    src/modules/YCrCbThresholdModule.cpp
    contrib/bitmap_munkres/match.c
)

# Source files for mantle daemon
set(DAEMON_SOURCES
    src/mantle.cpp
)

# Platform-specific sources
if(WIN32)
    list(APPEND DAEMON_SOURCES contrib/XgetOpt/XgetOpt.cxx)
    add_definitions(-DWIN32)
endif()

# Build libmantle library
add_library(libmantle STATIC ${LIBMANTLE_SOURCES})
target_link_libraries(libmantle ${OpenCV_LIBS} ${CMAKE_THREAD_LIBS_INIT} ${LIBLO_LIBRARIES}
    ${CMAKE_SOURCE_DIR}/contrib/ptypes-2.1.1/lib/libptypes.a
    ${CMAKE_SOURCE_DIR}/contrib/libfidtrack/libfidtrack.a)
target_link_directories(libmantle PUBLIC ${LIBLO_LIBRARY_DIRS})

# Build mantle executable
add_executable(mantle ${DAEMON_SOURCES})
target_link_libraries(mantle libmantle "-framework Cocoa" "-framework VideoToolbox" ${OpenCV_LIBS} ${CJSON_LIBRARIES} ${LIBEVENT_LIBRARIES})
target_link_directories(mantle PRIVATE ${CJSON_LIBRARY_DIRS} ${LIBEVENT_LIBRARY_DIRS})

# Platform-specific linking
if(WIN32)
    target_link_libraries(mantle ws2_32 user32)
endif()

# Installation rules
install(TARGETS mantle DESTINATION bin)

# Print build configuration
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "OpenCV version: ${OpenCV_VERSION}")
message(STATUS "OpenCV libs: ${OpenCV_LIBS}")

if(ONNXRUNTIME_FOUND)
    message(STATUS "onnxruntime found: CoreML backend enabled")
    target_compile_definitions(libmantle PUBLIC HAVE_ONNXRUNTIME)
    target_link_libraries(libmantle PkgConfig::ONNXRUNTIME)
    set_target_properties(mantle PROPERTIES BUILD_RPATH "${ONNXRUNTIME_LIBDIR}")
endif()
