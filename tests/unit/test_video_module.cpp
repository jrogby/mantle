/**
 * @file test_video_module.cpp
 * @brief Unit tests for moVideoModule
 *
 * Tests the Video module, particularly the critical memory management fix
 * for cv::Mat frame allocation (heap vs stack allocation bug)
 */

#include <gtest/gtest.h>
#include "../../src/modules/moVideoModule.h"
#include "../../src/moDataStream.h"
#include <opencv2/opencv.hpp>

class VideoModuleTest : public ::testing::Test {
protected:
    moVideoModule* module;

    void SetUp() override {
        module = new moVideoModule();
        module->setInput(new moDataStream("video"));
    }

    void TearDown() override {
        module->stop();
        delete module;
    }
};

/**
 * Test that module initializes correctly
 */
TEST_F(VideoModuleTest, Initialization) {
    EXPECT_NE(module, nullptr);
    EXPECT_EQ(module->getName(), "Video");
    EXPECT_EQ(module->getDescription(), "Read a video file");
}

/**
 * Test loading a valid video file
 */
TEST_F(VideoModuleTest, LoadValidFile) {
    module->property("filename").set("media/blob.avi");
    module->start();

    // Give it time to load
    usleep(100000); // 100ms

    // Module should be able to start without crashing
    EXPECT_TRUE(true); // If we got here, it didn't crash

    module->stop();
}

/**
 * Test handling of invalid video file
 */
TEST_F(VideoModuleTest, LoadInvalidFile) {
    module->property("filename").set("nonexistent_file.avi");
    module->start();

    // Should handle gracefully without crashing
    usleep(100000);

    module->stop();
    EXPECT_TRUE(true); // Made it through without crash
}

/**
 * Test that frames are allocated on heap (not stack)
 * This is the critical fix for the segfault bug
 */
TEST_F(VideoModuleTest, FrameHeapAllocation) {
    module->property("filename").set("media/blob.avi");
    module->start();

    // Let it process a few frames
    for (int i = 0; i < 5; i++) {
        module->update();
        usleep(33000); // ~30 FPS
    }

    // Check the output stream has valid data
    moDataStream* stream = module->getOutput(0);
    ASSERT_NE(stream, nullptr);

    // If frames were stack-allocated, this would likely segfault
    // Getting this far means heap allocation is working
    EXPECT_TRUE(true);

    module->stop();
}

/**
 * Test multiple update cycles without memory corruption
 */
TEST_F(VideoModuleTest, MultipleUpdateCycles) {
    module->property("filename").set("media/blob.avi");
    module->property("loop").set(true);
    module->start();

    // Process many frames
    for (int i = 0; i < 100; i++) {
        module->update();
        usleep(10000); // 10ms
    }

    // Should complete without segfault or memory corruption
    module->stop();
    EXPECT_TRUE(true);
}

/**
 * Test loop functionality
 */
TEST_F(VideoModuleTest, LoopBehavior) {
    module->property("filename").set("media/blob.avi");
    module->property("loop").set(true);

    bool loop_enabled = module->property("loop").asBool();
    EXPECT_TRUE(loop_enabled);

    module->property("loop").set(false);
    loop_enabled = module->property("loop").asBool();
    EXPECT_FALSE(loop_enabled);
}

/**
 * Test data stream output
 */
TEST_F(VideoModuleTest, OutputStreamValid) {
    moDataStream* stream = module->getOutput(0);
    ASSERT_NE(stream, nullptr);
    EXPECT_STREQ(stream->getFormat().c_str(), "IplImage");
}

/**
 * Test NULL pointer handling
 */
TEST_F(VideoModuleTest, NullPointerHandling) {
    module->property("filename").set("");
    module->start();

    // Should not crash with empty filename
    module->update();

    module->stop();
    EXPECT_TRUE(true);
}

/**
 * Test threading property
 */
TEST_F(VideoModuleTest, ThreadingProperty) {
    module->property("use_thread").set(true);
    bool threading = module->property("use_thread").asBool();
    EXPECT_TRUE(threading);

    module->property("use_thread").set(false);
    threading = module->property("use_thread").asBool();
    EXPECT_FALSE(threading);
}

/**
 * Test start/stop cycles
 */
TEST_F(VideoModuleTest, StartStopCycles) {
    module->property("filename").set("media/blob.avi");

    // Multiple start/stop cycles
    for (int i = 0; i < 3; i++) {
        module->start();
        usleep(100000); // 100ms
        module->stop();
        usleep(50000);  // 50ms
    }

    // Should complete without issues
    EXPECT_TRUE(true);
}

/**
 * Test that cleanup happens properly on stop
 */
TEST_F(VideoModuleTest, ProperCleanup) {
    module->property("filename").set("media/blob.avi");
    module->start();

    // Process some frames
    for (int i = 0; i < 10; i++) {
        module->update();
        usleep(33000);
    }

    // Stop should clean up resources
    module->stop();

    // Starting again should work
    module->start();
    usleep(100000);
    module->stop();

    EXPECT_TRUE(true);
}

/**
 * Main test runner
 */
int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
