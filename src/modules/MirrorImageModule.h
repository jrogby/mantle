
#pragma once

#include "ImageFilterModule.h"

namespace movid {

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

}  // namespace movid
