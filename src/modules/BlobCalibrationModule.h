
#pragma once

#include <vector>
#include "../DataStream.h"
#include "../DataGenericContainer.h"
#include "../Module.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

class BlobCalibrationModule : public Module {
 public:
  BlobCalibrationModule();
  virtual ~BlobCalibrationModule();
  virtual void guiFeedback(const std::string &type, double x, double y);
  virtual void guiBuild();

  void notifyData(DataStream *stream);
  void update();

  void start();
  void stop();
  void buildScreenPoints();
  void resetCalibration();
  void calibrate();
  bool calibrated;
  void notifyTriangulate();

 private:
  DataStream *input;
  DataStream *output;
  DataGenericList blobs;  // what the output stream points to
  DataGenericList next;   // built during a frame
  bool retriangulate;
  void triangulate();
  unsigned int active_point;
  unsigned int last_id;
  unsigned int last_finished_id;
  int current_duration;
  Point *current_touch;
  std::vector<Point> surfacePoints;
  std::map<int, Point> delaunayToScreen;  // Changed from CvSubdiv2DPoint* to vertex ID
  cv::Rect rect;
  cv::Subdiv2D *subdiv;  // Modern OpenCV C++ API
  void transformPoints();

  MODULE_INTERNALS();
};

}  // namespace mantle
