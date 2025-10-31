cmake_minimum_required(VERSION 3.14)
project(movid_tests)

# Set C++17 standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find required packages
find_package(OpenCV REQUIRED)
find_package(GTest REQUIRED)

# Include directories
include_directories(
    ${CMAKE_SOURCE_DIR}/../../src
    ${CMAKE_SOURCE_DIR}/../../contrib
    ${CMAKE_SOURCE_DIR}/../../contrib/ptypes-2.1.1/include
    ${CMAKE_SOURCE_DIR}/../../contrib/libevent-1.4.13-stable
    ${OpenCV_INCLUDE_DIRS}
    ${GTEST_INCLUDE_DIRS}
)

# Link directories
link_directories(
    ${CMAKE_SOURCE_DIR}/../../
    ${CMAKE_SOURCE_DIR}/../../build
    ${CMAKE_SOURCE_DIR}/../../contrib/ptypes-2.1.1/lib
    ${CMAKE_SOURCE_DIR}/../../contrib/libevent-1.4.13-stable/.libs
)

# Common libraries
set(COMMON_LIBS
    ${CMAKE_SOURCE_DIR}/../../libmovid.a
    ${CMAKE_SOURCE_DIR}/../../contrib/ptypes-2.1.1/lib/libptypes.a
    ${OpenCV_LIBS}
    ${GTEST_BOTH_LIBRARIES}
    pthread
)

# Test: Video Module
add_executable(test_video_module
    test_video_module.cpp
)
target_link_libraries(test_video_module
    ${COMMON_LIBS}
)

# Test: Pipeline
add_executable(test_pipeline
    test_pipeline.cpp
)
target_link_libraries(test_pipeline
    ${COMMON_LIBS}
)

# Enable testing
enable_testing()
add_test(NAME VideoModule COMMAND test_video_module)
add_test(NAME Pipeline COMMAND test_pipeline)

# Print configuration
message(STATUS "")
message(STATUS "Movid Test Suite Configuration")
message(STATUS "================================")
message(STATUS "C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "OpenCV Version: ${OpenCV_VERSION}")
message(STATUS "OpenCV Libraries: ${OpenCV_LIBS}")
message(STATUS "GTest Include: ${GTEST_INCLUDE_DIRS}")
message(STATUS "")
message(STATUS "Tests to build:")
message(STATUS "  - test_video_module")
message(STATUS "  - test_pipeline")
message(STATUS "")
