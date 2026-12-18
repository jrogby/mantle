#include "MaskModule.h"
#include "../Log.h"
#include "../Property.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(
    Mask, "native",
    "Blacks out the image wherever the mask is black. The mask comes from the second input, from an image file, or both; another "
    "size is scaled to the image. Set 'saveas' to save the current input frame, e.g. to paint a mask from it.");
MODULE_CLASSIFY(Mask, "filter", "cpu", "filter");

static void fileChanged(Property *prop, void *module) { static_cast<MaskModule *>(module)->requestLoad(); }
static void saveChanged(Property *prop, void *module) { static_cast<MaskModule *>(module)->requestSave(); }

MaskModule::MaskModule() {
  MODULE_INIT();
  this->input_mask = nullptr;
  this->declareInput(1, &this->input_mask, new DataStreamInfo("mask", "cv::Mat", "Mask image, optional (0 = black out, 255 = keep)"));
  this->properties["filename"] = new Property("", "Mask image file (black = masked out), empty = none");
  this->properties["filename"]->addCallback(fileChanged, this);
  this->addFilterParameter("filename");
  this->properties["saveas"] = new Property("", "Save the current input frame to this file path");
  this->properties["saveas"]->addCallback(saveChanged, this);
}

void MaskModule::stop() {
  ImageFilterModule::stop();
  this->masks.clear();
}

void MaskModule::notifyData(DataStream *input) {
  if(input == this->input_mask) {
    // copy now: the producer reuses its buffer (called under our module lock)
    input->lock();
    cv::Mat *m = static_cast<cv::Mat *>(input->getData());
    if(m != nullptr && !m->empty()) this->masks.add(input->getSeq(), m->clone());
    input->unlock();
    if(this->isStarted()) this->notifyUpdate();  // the image may have come first
  }
  if(input == this->input) ImageFilterModule::notifyData(input);
}

// the mask with the size and channels of the image
static cv::Mat fitted(const cv::Mat &mask, const cv::Mat &image) {
  cv::Mat m = mask;
  if(m.size() != image.size()) cv::resize(m, m, image.size(), 0, 0, cv::INTER_NEAREST);
  if(m.channels() != image.channels()) cv::cvtColor(m, m, m.channels() == 1 ? cv::COLOR_GRAY2BGR : cv::COLOR_BGR2GRAY);
  return m;
}

void MaskModule::applyFilter(cv::Mat &image) {
  if(this->save_image.exchange(false)) {
    std::string path = this->property("saveas").asString();
    if(!path.empty() && !cv::imwrite(path, image)) this->setError("unable to save " + path);
  }
  if(this->load_file.exchange(false)) {
    std::string path = this->property("filename").asString();
    this->file_mask = path.empty() ? cv::Mat() : cv::imread(Utils::resolvePath(path));
    if(!path.empty() && this->file_mask.empty()) this->setError("unable to load mask file " + path);
  }

  if(!this->file_mask.empty()) cv::bitwise_and(image, fitted(this->file_mask, image), image);
  if(this->input_mask != nullptr) {
    cv::Mat mask;
    this->lock();
    bool have = this->masks.pick(this->input_seq, mask);
    this->unlock();
    if(have)
      cv::bitwise_and(image, fitted(mask, image), image);
    else
      image.setTo(cv::Scalar::all(0));  // nothing shows before the first mask
  }
  *this->output_buffer = image;
}

}  // namespace mantle
