
#include <assert.h>

#include "../Log.h"
#include "../Module.h"
#include "../DataStream.h"
#include "CameraModule.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers
#include "InputScale.h"

namespace mantle {

MODULE_DECLARE(Camera, "native",
               "Captures live frames from a camera (selected by 'index') and outputs them as a source for the pipeline. Color frames go to "
               "the 'image' port (3-channel BGR); mono cameras output on 'image8'.");
MODULE_CLASSIFY(Camera, "source", "cpu", "");

CameraModule::CameraModule() : Module(MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();

  this->camera = nullptr;
  this->stream = new DataStream("cv::Mat");
  this->monochrome = new DataStream("cv::Mat");
  this->stream->setImmutable(true);  // every frame is a new image
  this->monochrome->setImmutable(true);

  // declare outputs
  this->declareOutput(0, &this->stream, new DataStreamInfo("image", "cv::Mat", "Color image from the camera (3-channel BGR, 8-bit)"));
  this->declareOutput(
      1, &this->monochrome,
      new DataStreamInfo("image8", "cv::Mat",
                         "Grayscale image from the camera (1-channel, 8-bit; only used if the camera delivers mono frames)"));

  // declare properties
  this->properties["index"] = new Property(0, "Camera device index (0 = first camera)");
  this->properties["scale"] = inputScaleProperty();
  this->property("use_thread").set(true);  // read() blocks until the next frame: keep that off the main loop
}

CameraModule::~CameraModule() {}

void CameraModule::start() {
  assert(this->camera == nullptr);
  LOGM(MANTLE_TRACE, "start camera");

  this->camera = new cv::VideoCapture(this->property("index").asInteger());
  if(this->camera == nullptr || !this->camera->isOpened()) {
    LOGM(MANTLE_ERROR, "could not load camera: " << this->property("index").asInteger());
    this->setError("Unable to open camera");
    if(this->camera != nullptr) {
      delete this->camera;
      this->camera = nullptr;
    }
  }
  this->held.release();
  Module::start();
}

void CameraModule::stop() {
  Module::stop();
  if(this->camera != nullptr) {
    LOGM(MANTLE_TRACE, "release camera");
    this->camera->release();
    delete this->camera;
    this->camera = nullptr;
  }
}

void CameraModule::update() {
  if(Module::paused && this->camera != nullptr) {
    // hold the last frame; push it again when something in the pipeline changed
    if(this->held.empty() || this->held_gen == Module::refresh_gen) {
      this->statsNoFrame();
      return;
    }
    this->held_gen = Module::refresh_gen;
    DataStream *out = (this->held.channels() == 1) ? this->monochrome : this->stream;
    out->lock();
    this->frame = this->held.clone();  // a copy: downstream must not change the held frame
    out->unlock();
    out->push(&this->frame);
    this->notifyUpdate();
    return;
  }
  if(this->camera != nullptr) {
    // push a new image on the stream
    LOGM(MANTLE_TRACE, "push a new image on the stream");
    cv::Mat captured;
    bool got = this->camera->read(captured);
    // read() blocks until the camera delivers a frame: that is waiting, not processing
    this->statsMarkWait();
    if(got && !captured.empty()) {
      inputScale(captured, captured, inputScaleFactor(this->property("scale").asString()));
      DataStream *out = (captured.channels() == 1) ? this->monochrome : this->stream;
      // swap in the new frame under the stream lock so readers never see a half-updated Mat
      out->lock();
      this->frame = captured;
      out->unlock();
      this->held = captured;
      this->held_gen = Module::refresh_gen;
      if(captured.channels() == 3)
        this->stream->push(&this->frame);
      else if(captured.channels() == 1)
        this->monochrome->push(&this->frame);
      else {
        std::cout << "CAMERA: Unsupported amount of camera image channels " << captured.channels() << std::endl;
        assert(0);
      }
      this->schedulePoll();
    }
  }
}

void CameraModule::poll() {
  this->schedulePoll();
  Module::poll();
}

}  // namespace mantle
