
#include <assert.h>

#include "../Log.h"
#include "../Module.h"
#include "../DataStream.h"
#include "ImageModule.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers
#include "InputScale.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(Image, "native",
               "Loads a static image file and outputs it repeatedly as a source, useful for testing a pipeline without a camera. Output is "
               "a 3-channel BGR image.");
MODULE_CLASSIFY(Image, "source", "cpu", "");

void fileChangedCallback(Property *prop, void *_inst) {
  ImageModule *inst = static_cast<ImageModule *>(_inst);
  inst->reloadImage();
}

static void scaleChangedCallback(Property *prop, void *_inst) {
  ImageModule *inst = static_cast<ImageModule *>(_inst);
  if(inst->isStarted()) inst->reloadImage();
}

ImageModule::ImageModule() : Module(MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();

  this->image = nullptr;
  this->stream = new DataStream("cv::Mat");
  this->stream->setImmutable(true);  // the loaded image never changes (a reload is a new one)

  // declare outputs
  this->declareOutput(0, &this->stream, new DataStreamInfo("image", "cv::Mat", "Image loaded from file (3-channel BGR, 8-bit)"));

  // declare properties
  this->properties["filename"] = new Property("", "Path of the image file to load");
  this->properties["filename"]->addCallback(fileChangedCallback, this);
  this->properties["scale"] = inputScaleProperty();
  this->properties["scale"]->addCallback(scaleChangedCallback, this);
}

ImageModule::~ImageModule() {}

void ImageModule::reloadImage() {
  if(this->image != nullptr) {
    this->stream->clear(this->image);  // threaded readers must not see it once freed
    delete this->image;
    this->image = nullptr;
  }
  cv::Mat loaded = cv::imread(Utils::resolvePath(this->property("filename").asString()));
  inputScale(loaded, loaded, inputScaleFactor(this->property("scale").asString()));
  this->image = new cv::Mat(loaded);
  if(this->image->empty()) {
    LOGM(MANTLE_ERROR, "could not load image: " << this->property("filename").asString());
    this->setError("unable to load image");
  } else {
    this->notifyUpdate();
  }
}

void ImageModule::start() {
  if(this->image != nullptr) this->stop();

  Module::start();
  this->reloadImage();
}

void ImageModule::stop() {
  Module::stop();
  if(this->image != nullptr) {
    LOGM(MANTLE_TRACE, "release Image");
    this->stream->clear(this->image);
    delete this->image;
    this->image = nullptr;
  }
}

void ImageModule::update() {
  if(this->image != nullptr) {
    // push a new image on the stream
    LOGM(MANTLE_TRACE, "push a new image on the stream");
    this->stream->push(this->image);
  }
}

}  // namespace mantle
