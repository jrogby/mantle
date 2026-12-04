
#include <assert.h>

#include "../Log.h"
#include "../Module.h"
#include "../DataStream.h"
#include "BinaryMaskModule.h"

namespace mantle {

MODULE_DECLARE(BinaryMask, "native",
               "Masks the first image with the second: pixels are bitwise ANDed, so everything black in the mask becomes black in the "
               "output. Both images must have the same size and channel count; typically the mask is a binary (0/255) image.");

BinaryMaskModule::BinaryMaskModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();

  this->input = nullptr;
  this->mask = nullptr;
  this->output = new DataStream("cv::Mat");
  this->output_buffer = nullptr;

  // declare inputs/output
  this->declareInput(0, &this->input, new DataStreamInfo("image", "cv::Mat", "Image to mask (same size and channels as the mask)"));
  this->declareInput(1, &this->mask, new DataStreamInfo("mask", "cv::Mat", "Mask image (0 = black out, 255 = keep)"));
  this->declareOutput(0, &this->output, new DataStreamInfo("masked", "cv::Mat", "Masked image (same format as the input image)"));
}

BinaryMaskModule::~BinaryMaskModule() {}

void BinaryMaskModule::notifyData(DataStream* input) {
  cv::Mat* src = static_cast<cv::Mat*>(input->getData());
  assert(input->getFormat() == "cv::Mat");
  if(src == nullptr) return;

  if(this->output_buffer == nullptr) {
    this->output_buffer = new cv::Mat(src->size(), src->type());
    this->split = new cv::Mat(src->size(), CV_MAKETYPE(src->depth(), 1));
  } else {
    if(this->output_buffer->cols != src->cols || this->output_buffer->rows != src->rows) {
      LOG(MANTLE_CRITICAL, "cannot mask images with different sizes");
    }
  }

  this->notifyUpdate();
}

void BinaryMaskModule::update() {
  cv::Mat d1, d2;
  if(this->input == nullptr || this->output_buffer == nullptr) return;

  this->input->lock();
  cv::Mat* src1 = static_cast<cv::Mat*>(this->input->getData());
  if(src1 == nullptr) {
    this->input->unlock();
    return;
  }
  d1 = src1->clone();
  this->input->unlock();

  if(this->mask == nullptr)
    return;
  else {
    this->mask->lock();
    cv::Mat* src2 = static_cast<cv::Mat*>(this->mask->getData());
    if(src2 == nullptr) {
      this->mask->unlock();
      return;
    }
    d2 = src2->clone();
    this->mask->unlock();

    cv::bitwise_and(d1, d2, *this->output_buffer);
  }

  this->output->push(this->output_buffer);
}

}  // namespace mantle
