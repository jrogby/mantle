
#pragma once

#include <string>
#include "OpenCVCompat.h"  // OpenCV 5.x headers
#include "../Module.h"
#include "../DataStream.h"

namespace mantle {

// Thread-safe publish of an image to a stream: consumers copy the data under the
// stream lock, so swapping the Mat header under that lock means they never see a
// half-written frame (needed when the producer runs in its own thread).
static inline void publishMat(DataStream *ds, cv::Mat &dst, const cv::Mat &src) {
  if(ds) ds->lock();
  dst = src;
  if(ds) ds->unlock();
}

class ImageFilterModule : public Module {
 public:
  ImageFilterModule();
  virtual ~ImageFilterModule();

  virtual void notifyData(DataStream *source);
  virtual void update();
  virtual void stop();

  void setInputType(int n, const std::string &type);
  void setOutputType(int n, const std::string &type);
  void requestUpdate();

 protected:
  DataStream *input;
  DataStream *output;
  DataStream *output_dispatcher;
  cv::Mat *output_buffer;
  long input_seq = 0;  // frame number of the image being filtered (0 = unknown)

  // applyFilter() writes into its 'image' argument, or makes it the output:
  // it gets a private copy. A filter that only reads it returns false and gets
  // the input itself when the producer never changes pushed images (no clone).
  virtual bool modifiesInput() const { return true; }

  virtual void applyFilter(cv::Mat &image) = 0;
  virtual void allocateBuffers();
  virtual bool needBufferAllocation();
  void addFilterParameter(const std::string &name);
};

}  // namespace mantle
