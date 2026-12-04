
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class MirrorImageModule : public ImageFilterModule {
 public:
  MirrorImageModule();
  virtual ~MirrorImageModule();

 protected:
  int toCvType(const std::string &axis);
  void applyFilter(cv::Mat &image);
  int width{}, height{};

  MODULE_INTERNALS();
};

}  // namespace mantle
