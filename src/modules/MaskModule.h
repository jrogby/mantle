
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class MaskModule : public ImageFilterModule {
 public:
  MaskModule();
  virtual ~MaskModule();

  void reloadMask();

  bool save_data;

 protected:
  cv::Mat* mask_buffer;

  void applyFilter(cv::Mat& image);

  MODULE_INTERNALS();
};

}  // namespace mantle
