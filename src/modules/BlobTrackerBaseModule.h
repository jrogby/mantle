
#pragma once

#include <atomic>
#include "../Module.h"
#include "../DataStream.h"
#include "../DataGenericContainer.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {
// Needed for thread-safe increment of the static ID if we have more than
// one tracker.

class BlobTrackerBaseModule : public Module {
 public:
  BlobTrackerBaseModule();
  virtual ~BlobTrackerBaseModule();

  void notifyData(DataStream* stream);
  void update();

 protected:
  static std::atomic<int> id_counter;
  DataGenericList* new_blobs;
  DataGenericList* old_blobs;
  DataGenericList* adolescent;

  DataStream* input;
  DataStream* output;

  virtual void trackBlobs();
  void trackAngles();

  MODULE_INTERNALS();
};

}  // namespace mantle
