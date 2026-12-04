
#include <assert.h>
#include "MaskModule.h"
#include "../Log.h"
#include "../Utils.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(
    Mask, "native",
    "Masks the image with a mask loaded from 'filename': pixels are bitwise ANDed, so black areas of the mask become black. Mask must "
    "match the input's size and channels; set 'saveas' to save the current input frame (e.g. to paint a mask from it).");

void internal_saveas_cb(Property *prop, void *_inst) {
  MaskModule *inst = static_cast<MaskModule *>(_inst);
  inst->save_data = true;
}

void maskfileChangedCallback(Property *prop, void *_inst) {
  MaskModule *inst = static_cast<MaskModule *>(_inst);
  inst->reloadMask();
}

MaskModule::MaskModule() : ImageFilterModule() {
  MODULE_INIT();

  // declare properties
  this->properties["saveas"] = new Property("", "Save the current input frame to this file path");
  this->properties["saveas"]->addCallback(internal_saveas_cb, this);
  this->properties["filename"] = new Property("", "Path of the mask image file (black = masked out)");
  this->properties["filename"]->addCallback(maskfileChangedCallback, this);

  this->mask_buffer = nullptr;
  this->save_data = false;
}

MaskModule::~MaskModule() {
  if(this->mask_buffer != nullptr) delete this->mask_buffer;
}

void MaskModule::applyFilter(cv::Mat &image) {
  assert(this->output_buffer != nullptr);

  if(image.empty()) return;

  if(this->save_data) {
    LOGM(MANTLE_INFO, "saving current image as " << this->property("saveas").asString());
    cv::imwrite(this->property("saveas").asString().c_str(), image);
    this->save_data = false;
  }

  // do masking
  if(this->mask_buffer != nullptr) {
    cv::bitwise_and(image, *this->mask_buffer, *this->output_buffer);
  } else {
    image.copyTo(*this->output_buffer);
  }
}

void MaskModule::reloadMask() {
  if(this->mask_buffer != nullptr) {
    delete this->mask_buffer;
    this->mask_buffer = nullptr;
  }

  cv::Mat loaded = cv::imread(Utils::resolvePath(this->property("filename").asString()));
  if(loaded.empty()) {
    LOGM(MANTLE_ERROR, "could not load mask file: " << this->property("filename").asString());
    this->setError("unable to load mask file");
  } else {
    this->mask_buffer = new cv::Mat(loaded);
    this->notifyUpdate();
  }
}

}  // namespace mantle
