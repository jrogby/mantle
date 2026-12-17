#pragma once

#include "../SeqHistory.h"
#include "ImageFilterModule.h"

namespace mantle {

// Blacks out parts of an image: mask from a file and / or from the second input
class MaskModule : public ImageFilterModule {
 public:
  MaskModule();

  void notifyData(DataStream *input) override;
  void stop() override;
  void requestLoad() { this->load_file = true; }
  void requestSave() { this->save_image = true; }

 protected:
  void applyFilter(cv::Mat &image) override;

 private:
  DataStream *input_mask;
  SeqHistory<cv::Mat> masks;  // from input 1, by frame number
  cv::Mat file_mask;
  std::atomic<bool> load_file{false}, save_image{false};

  MODULE_INTERNALS();
};

}  // namespace mantle
