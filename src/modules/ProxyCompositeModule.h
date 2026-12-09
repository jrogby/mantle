#pragma once

#include <deque>
#include <mutex>
#include "../Module.h"
#include "../Frame.h"
#include "OpenCVCompat.h"

namespace mantle {

class DataStream;

// Puts the result of processing a proxy back into the full-resolution frame
class ProxyCompositeModule : public Module {
 public:
  ProxyCompositeModule();
  virtual ~ProxyCompositeModule();

  virtual void notifyData(DataStream *source);
  virtual void update();
  virtual std::string statusText();

 private:
  DataStream *in_full;       // Frame: full-resolution source frame
  DataStream *in_proxy;      // cv::Mat: the proxy as the source produced it
  DataStream *in_processed;  // cv::Mat: the proxy after processing
  DataStream *fout;          // Frame: full-resolution result
  DataStream *mout;          // cv::Mat: result as image (converted when connected)

  // source frames by frame number, waiting for their processed proxy
  struct Pending {
    long seq;
    FramePtr full;
    cv::Mat proxy;
  };
  std::mutex mtx;
  std::deque<Pending> pending;
  FramePtr last_full;  // inputs 0 and 1 arrive separately: pair them by frame number
  long last_full_seq = -1;
  cv::Mat last_proxy;
  long last_proxy_seq = -1;
  void pairSource();  // mtx held

  FramePtr out_frame;
  cv::Mat out_mat;
  long missed = 0;
  double changed = 0;  // share of the frame that was replaced

  MODULE_INTERNALS();
};

}  // namespace mantle
