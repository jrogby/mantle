
#pragma once

#include <vector>
#include "ImageFilterModule.h"
#include "../DataGenericContainer.h"

namespace mantle {

class BlobFinderModule : public ImageFilterModule {
 public:
  BlobFinderModule();
  virtual ~BlobFinderModule();

 protected:
  void clearBlobs();
  void applyFilter(cv::Mat &image);

  DataGenericList *blobs;
  DataStream *output_data;

  MODULE_INTERNALS();
};

}  // namespace mantle
