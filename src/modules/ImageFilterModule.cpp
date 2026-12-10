
#include <assert.h>
#include "ImageFilterModule.h"
#include "../Log.h"
#include "../DataStream.h"

namespace mantle {

LOG_DECLARE("ImageFilter");

// Callback function for property changes - triggers reprocessing
static void imagefilter_property_changed(Property* property, void* userdata) {
  ImageFilterModule* module = static_cast<ImageFilterModule*>(userdata);
  // Trigger reprocessing by calling the module's public method
  module->requestUpdate();
}

ImageFilterModule::ImageFilterModule() : Module(MANTLE_MODULE_OUTPUT | MANTLE_MODULE_INPUT) {
  this->input = nullptr;
  this->output = new DataStream("cv::Mat");
  this->output_dispatcher = this->output;
  this->output_buffer = nullptr;

  // declare input/output
  this->declareInput(
      0, &this->input,
      new DataStreamInfo("image", "cv::Mat", "Image to process (8-bit; see the module description for the expected channels)"));
  this->declareOutput(0, &this->output, new DataStreamInfo("image", "cv::Mat", "Processed image (same size as the input)"));
}

ImageFilterModule::~ImageFilterModule() {
  delete this->output;
  if(this->output_buffer != nullptr) delete this->output_buffer;
}

void ImageFilterModule::stop() {
  Module::stop();
  if(this->output_buffer != nullptr) {
    // downstream modules running in their own thread may still read our
    // output: detach it under the stream lock before freeing it
    if(this->output_dispatcher != nullptr) this->output_dispatcher->clear(this->output_buffer);
    delete this->output_buffer;
    this->output_buffer = nullptr;
  }
}

void ImageFilterModule::notifyData(DataStream* input) {
  // ensure that input data is cv::Mat
  assert(input != nullptr);
  assert(input == this->input);
  assert(input->getFormat() == "cv::Mat");

  cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());

  // Reallocate if needed (size or type changed)
  if(this->needBufferAllocation()) {
    input->lock();
    this->allocateBuffers();
    input->unlock();
  }

  this->notifyUpdate();
}

bool ImageFilterModule::needBufferAllocation() { return (this->output_buffer == nullptr) ? true : false; }

void ImageFilterModule::allocateBuffers() {
  cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());
  if(src == nullptr || src->empty()) return;
  LOGM(MANTLE_DEBUG, "Allocating output buffer for image filter");
  if(this->output_buffer != nullptr) {
    if(this->output_dispatcher != nullptr) this->output_dispatcher->clear(this->output_buffer);
    delete this->output_buffer;
  }
  this->output_buffer = new cv::Mat(src->size(), src->type());
}

void ImageFilterModule::addFilterParameter(const std::string& name) {
  // Add a callback to the named property to trigger reprocessing
  if(this->properties.find(name) != this->properties.end()) { this->properties[name]->addCallback(imagefilter_property_changed, this); }
}

void ImageFilterModule::setInputType(int n, const std::string& type) {
  if(n == 0 && this->input != nullptr) this->input->setFormat(type);
}

void ImageFilterModule::setOutputType(int n, const std::string& type) {
  if(n == 0 && this->output != nullptr) this->output->setFormat(type);
}

void ImageFilterModule::requestUpdate() {
  // Public method to trigger reprocessing
  // This is called when properties change (from the HTTP thread).
  // notifyUpdate() only flags the module; the pipeline loop reprocesses on its
  // next pass, so rapid property changes coalesce into one update per frame.
  // Don't let a property edit auto-start a stopped module.
  if(!this->isStarted()) return;
  this->notifyUpdate();
}

void ImageFilterModule::update() {
  cv::Mat src_copy;

  // local copy: the input can be disconnected from the HTTP thread at any time
  DataStream* in = this->input;
  if(in == nullptr) return;

  in->lock();

  // don't pass data to filter if source is NULL
  if(in->getData() != nullptr) {
    // duplicate the image, and release as fast as we can the input lock.
    cv::Mat* src = static_cast<cv::Mat*>(in->getData());
    src_copy = src->clone();
    this->input_seq = in->getSeq();
    in->unlock();
    this->inputsCopied();  // upstream may produce the next frame now

    // skip empty frames (e.g. source not producing yet); OpenCV asserts on them
    if(src_copy.empty() || this->output_buffer == nullptr) return;

    // apply the filter into a private frame, then publish it under the output
    // lock: with use_thread the filter runs while consumers read the output
    cv::Mat* published = this->output_buffer;
    cv::Mat work;
    if(!published->empty()) work.create(published->size(), published->type());  // filters that write in place need a buffer
    this->output_buffer = &work;
    this->applyFilter(src_copy);
    this->output_buffer = published;
    publishMat(this->output_dispatcher, *published, work);

    // push the filtered data, stamped with the image's own frame number (not
    // a newer one from a side input such as faces): consumers pair by it
    if(this->input_seq > 0) Module::setCurrentSeq(this->input_seq);
    this->output_dispatcher->push(published);
  } else {
    in->unlock();
  }
}

//
// ImageFilter that handle cv::Mat with different channel counts
//
ImageFilterModule8::ImageFilterModule8() : ImageFilterModule() {
  this->output8 = new DataStream("cv::Mat");
  this->setInputType(0, "cv::Mat");
  this->declareOutput(
      1, &this->output8,
      new DataStreamInfo("image8", "cv::Mat", "Processed image when it is 1-channel grayscale (color results go to 'image')"));
}

ImageFilterModule8::~ImageFilterModule8() { delete this->output8; }

void ImageFilterModule8::allocateBuffers() {
  ImageFilterModule::allocateBuffers();
  if(this->output_buffer == nullptr) return;

  // if we are using a grayscale image (1 channel)
  // move the data to another output port
  if(this->output_buffer->channels() == 1)
    this->output_dispatcher = this->output8;
  else
    this->output_dispatcher = this->output;
}

bool ImageFilterModule8::needBufferAllocation() {
  cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());
  if(ImageFilterModule::needBufferAllocation()) return true;
  if(src == nullptr || src->empty()) return false;
  if(this->output_buffer->channels() != src->channels()) return true;
  return false;
}

}  // namespace mantle
