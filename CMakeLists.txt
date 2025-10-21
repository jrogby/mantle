# CMakeLists.txt for Movid
# Alternative build system to SCons for those who prefer CMake
# Note: The primary build system is still SCons (SConstruct)

cmake_minimum_required(VERSION 3.10)
project(Movid VERSION 1.0 LANGUAGES CXX C)

# Set C++ standard
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Build options
option(BUILD_DEBUG "Build with debug symbols" OFF)

# Set build type
if(BUILD_DEBUG)
    set(CMAKE_BUILD_TYPE Debug)
else()
    set(CMAKE_BUILD_TYPE Release)
endif()

# Find required packages
find_package(OpenCV REQUIRED)
find_package(Threads REQUIRED)

# Include directories
include_directories(
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/contrib
    ${CMAKE_SOURCE_DIR}/contrib/cJSON
    ${CMAKE_SOURCE_DIR}/contrib/bitmap_munkres
    ${CMAKE_SOURCE_DIR}/contrib/libfidtrack
    ${CMAKE_SOURCE_DIR}/contrib/ptypes-2.1.1/include
    ${CMAKE_SOURCE_DIR}/contrib/WOscLib-00.09
    ${CMAKE_SOURCE_DIR}/contrib/libevent-1.4.13-stable
    ${OpenCV_INCLUDE_DIRS}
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
    contrib/cJSON/cJSON.c
)

# Platform-specific sources
if(WIN32)
    list(APPEND DAEMON_SOURCES contrib/XgetOpt/XgetOpt.cxx)
    add_definitions(-DWIN32)
endif()

# Build libmovid library
add_library(libmovid STATIC ${LIBMOVID_SOURCES})
target_link_libraries(libmovid ${OpenCV_LIBS} ${CMAKE_THREAD_LIBS_INIT})

# Build movid executable
add_executable(movid ${DAEMON_SOURCES})
target_link_libraries(movid libmovid ${OpenCV_LIBS})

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
