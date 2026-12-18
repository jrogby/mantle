
#include <assert.h>

#include "../Log.h"
#include "../Module.h"
#include "../DataStream.h"
#include "CombineModule.h"

namespace mantle {

MODULE_DECLARE(Combine, "native",
               "Overlays the second image on top of the first: wherever the second image's first channel is non-zero it replaces the first "
               "image, black is transparent. Both images must have the same size; useful for drawing debug output over the camera image.");
MODULE_CLASSIFY(Combine, "utility", "cpu", "compare");

CombineModule::CombineModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();

  this->input1 = nullptr;
  this->input2 = nullptr;
  this->output = new DataStream("cv::Mat");
  this->output_buffer = nullptr;

  // declare inputs/output
  this->declareInput(0, &this->input1, new DataStreamInfo("image1", "cv::Mat", "Background image"));
  this->declareInput(1, &this->input2,
                     new DataStreamInfo("image2", "cv::Mat", "Overlay image, same size and type; black pixels are transparent"));
  this->declareOutput(0, &this->output, new DataStreamInfo("combine", "cv::Mat", "Background with the overlay drawn on top"));
}

CombineModule::~CombineModule() {}

void CombineModule::notifyData(DataStream* input) {
  cv::Mat* src = static_cast<cv::Mat*>(input->getData());
  assert(input->getFormat() == "cv::Mat");
  if(src == nullptr) return;

  if(this->output_buffer == nullptr) {
    this->output_buffer = new cv::Mat(src->size(), CV_MAKETYPE(src->depth(), src->channels()));
    this->split = new cv::Mat(src->size(), CV_MAKETYPE(src->depth(), 1));
  } else {
    if(this->output_buffer->cols != src->cols || this->output_buffer->rows != src->rows) {
      LOG(MANTLE_CRITICAL, "cannot combine image with different size");
    }
  }

  this->notifyUpdate();
}

void CombineModule::update() {
  cv::Mat *d1 = nullptr, *d2 = nullptr;
  if(this->input1 == nullptr || this->output_buffer == nullptr) return;

  this->input1->lock();
  d1 = static_cast<cv::Mat*>(this->input1->getData());
  if(d1 == nullptr) {
    this->input1->unlock();
    return;
  }

  cv::Mat d1_clone = d1->clone();
  this->input1->unlock();

  if(this->input2 == nullptr) {
    d1_clone.copyTo(*this->output_buffer);
  } else {
    this->input2->lock();
    d2 = static_cast<cv::Mat*>(this->input2->getData());
    if(d2 == nullptr) {
      this->input2->unlock();
      return;
    }

    cv::Mat d2_clone = d2->clone();
    this->input2->unlock();

    // Extract channel from d2 for mask
    std::vector<cv::Mat> channels;
    cv::split(d2_clone, channels);
    *this->split = channels[0];  // Use first channel as mask

    // Copy d1 to output
    d1_clone.copyTo(*this->output_buffer);

    // Copy d2 to output using mask
    d2_clone.copyTo(*this->output_buffer, *this->split);
  }

  this->output->push(this->output_buffer);
}

}  // namespace mantle
