#pragma once

#include <map>
#include <vector>
#include "FaceAnalysisBase.h"
#include "OnnxModel.h"
#include "PointSmoother.h"

namespace mantle {

// 478-point 3-D face mesh (MediaPipe) per face, drawn as lines, points or a
// shaded mask. See FaceMeshModule.cpp.
class FaceMeshModule : public FaceAnalysisBase {
 public:
  FaceMeshModule();
  virtual ~FaceMeshModule();
  virtual void stop();
  virtual std::string statusText();
  virtual std::string infoText();
  void requestModelReload() { this->model_loaded = false; }

 protected:
  void analyze(const cv::Mat &frame, DataGenericList &faces, cv::Mat &out);

 private:
  typedef std::vector<cv::Point3f> Mesh;  // pixels of the frame; z: depth, smaller is closer
  // where the model looks: a square, turned with the head
  struct Crop {
    cv::Point2f center;
    float side = 0, angle = 0;  // rad
  };
  void loadModel();
  static bool cropFromFace(DataGenericContainer *c, float W, float H, Crop &crop);
  static Crop cropFromMesh(const Mesh &m);
  double run(const cv::Mat &frame, const Crop &crop, Mesh &m);
  void draw(cv::Mat &out, const Mesh &m);

  bool findExpressions(const Mesh &m, DataGenericContainer *c);
  void drawValues(cv::Mat &out, const Mesh &m, DataGenericContainer *c);

  OnnxModel net, expression_net;
  bool model_loaded = false;
  struct Last {
    Mesh mesh;
    long frame = 0;
  };
  std::map<int, Last> last;  // by face id: the next crop comes from the mesh before
  PointSmoother<cv::Point3f> smoother;
  long frame_no = 0;
  int64 last_tick = 0;
  int found = 0;
  double last_ms = 0;

  MODULE_INTERNALS();
};

}  // namespace mantle
