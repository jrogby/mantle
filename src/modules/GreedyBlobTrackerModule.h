
#pragma once

#include "AbstractBlobTrackerModule.h"

namespace movid {

class GreedyBlobTrackerModule : public AbstractBlobTrackerModule {
 public:
  GreedyBlobTrackerModule();

 protected:
  std::vector<int> reused;
  virtual void trackBlobs();
  MODULE_INTERNALS();
};

}  // namespace movid
