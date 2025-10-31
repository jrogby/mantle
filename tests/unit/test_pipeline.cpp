/**
 * @file test_pipeline.cpp
 * @brief Unit tests for moPipeline
 *
 * Tests pipeline management, module creation, connections, and lifecycle
 */

#include <gtest/gtest.h>
#include "../../src/moPipeline.h"
#include "../../src/moFactory.h"
#include "../../src/moModule.h"

class PipelineTest : public ::testing::Test {
protected:
    moPipeline* pipeline;
    moFactory* factory;

    void SetUp() override {
        factory = moFactory::getInstance();
        pipeline = new moPipeline();
    }

    void TearDown() override {
        pipeline->stop();
        pipeline->clear();
        delete pipeline;
    }
};

/**
 * Test pipeline initialization
 */
TEST_F(PipelineTest, Initialization) {
    EXPECT_NE(pipeline, nullptr);
    EXPECT_EQ(pipeline->size(), 0);
}

/**
 * Test adding a module
 */
TEST_F(PipelineTest, AddModule) {
    moModule* module = factory->create("Image");
    ASSERT_NE(module, nullptr);

    pipeline->addModule(module);
    EXPECT_EQ(pipeline->size(), 1);
}

/**
 * Test removing a module
 */
TEST_F(PipelineTest, RemoveModule) {
    moModule* module = factory->create("Image");
    ASSERT_NE(module, nullptr);

    pipeline->addModule(module);
    EXPECT_EQ(pipeline->size(), 1);

    pipeline->removeModule(module->property("id").asString());
    EXPECT_EQ(pipeline->size(), 0);
}

/**
 * Test connecting two modules
 */
TEST_F(PipelineTest, ConnectModules) {
    moModule* src = factory->create("Image");
    moModule* dst = factory->create("GrayScale");

    ASSERT_NE(src, nullptr);
    ASSERT_NE(dst, nullptr);

    pipeline->addModule(src);
    pipeline->addModule(dst);

    // Connect src output 0 to dst input 0
    bool connected = pipeline->connect(
        src->property("id").asString(), 0,
        dst->property("id").asString(), 0
    );

    EXPECT_TRUE(connected);
}

/**
 * Test disconnecting modules
 */
TEST_F(PipelineTest, DisconnectModules) {
    moModule* src = factory->create("Image");
    moModule* dst = factory->create("GrayScale");

    ASSERT_NE(src, nullptr);
    ASSERT_NE(dst, nullptr);

    pipeline->addModule(src);
    pipeline->addModule(dst);
    pipeline->connect(
        src->property("id").asString(), 0,
        dst->property("id").asString(), 0
    );

    // Disconnect
    bool disconnected = pipeline->disconnect(
        src->property("id").asString(), 0
    );

    EXPECT_TRUE(disconnected);
}

/**
 * Test starting the pipeline
 */
TEST_F(PipelineTest, StartPipeline) {
    moModule* module = factory->create("Image");
    ASSERT_NE(module, nullptr);

    pipeline->addModule(module);
    pipeline->start();

    // Give it a moment
    usleep(100000);

    EXPECT_TRUE(pipeline->isStarted());

    pipeline->stop();
}

/**
 * Test stopping the pipeline
 */
TEST_F(PipelineTest, StopPipeline) {
    moModule* module = factory->create("Image");
    ASSERT_NE(module, nullptr);

    pipeline->addModule(module);
    pipeline->start();
    usleep(100000);

    pipeline->stop();
    EXPECT_FALSE(pipeline->isStarted());
}

/**
 * Test clearing the pipeline
 */
TEST_F(PipelineTest, ClearPipeline) {
    moModule* m1 = factory->create("Image");
    moModule* m2 = factory->create("GrayScale");

    pipeline->addModule(m1);
    pipeline->addModule(m2);
    EXPECT_EQ(pipeline->size(), 2);

    pipeline->clear();
    EXPECT_EQ(pipeline->size(), 0);
}

/**
 * Test finding module by name
 */
TEST_F(PipelineTest, FindModuleByName) {
    moModule* module = factory->create("Image");
    ASSERT_NE(module, nullptr);

    std::string module_id = module->property("id").asString();
    pipeline->addModule(module);

    moModule* found = pipeline->getModule(module_id);
    EXPECT_EQ(found, module);
}

/**
 * Test multiple start/stop cycles
 */
TEST_F(PipelineTest, MultipleStartStopCycles) {
    moModule* module = factory->create("Image");
    pipeline->addModule(module);

    for (int i = 0; i < 3; i++) {
        pipeline->start();
        usleep(100000);
        EXPECT_TRUE(pipeline->isStarted());

        pipeline->stop();
        usleep(50000);
        EXPECT_FALSE(pipeline->isStarted());
    }
}

/**
 * Test creating a simple processing chain
 */
TEST_F(PipelineTest, SimpleProcessingChain) {
    // Create: Image → GrayScale → Threshold
    moModule* image = factory->create("Image");
    moModule* gray = factory->create("GrayScale");
    moModule* thresh = factory->create("Threshold");

    ASSERT_NE(image, nullptr);
    ASSERT_NE(gray, nullptr);
    ASSERT_NE(thresh, nullptr);

    pipeline->addModule(image);
    pipeline->addModule(gray);
    pipeline->addModule(thresh);

    pipeline->connect(
        image->property("id").asString(), 0,
        gray->property("id").asString(), 0
    );

    pipeline->connect(
        gray->property("id").asString(), 0,
        thresh->property("id").asString(), 0
    );

    EXPECT_EQ(pipeline->size(), 3);

    pipeline->start();
    usleep(200000); // 200ms
    pipeline->stop();

    EXPECT_TRUE(true); // Made it through without crash
}

/**
 * Main test runner
 */
int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
