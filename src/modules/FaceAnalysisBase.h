#pragma once

#include <memory>
#include <string>
#include "../DataGenericContainer.h"
#include "../SeqHistory.h"
#include "ImageFilterModule.h"

namespace mantle {

/*
 * Base for modules that add to the face data of FaceDetector (FaceLandmarks,
 * HeadPose): image + faces in, the same faces with more fields out.
 *
 * Input 0: image (FaceDetector 'source'). Input 1: faces (FaceDetector or
 * another FaceAnalysis module). The face list of frame N is paired with the
 * image of frame N, copied, handed to analyze(), and published on output 1
 * before the image goes out on output 0, so consumers stay in sync.
 */
class FaceAnalysisBase : public ImageFilterModule {
 public:
  FaceAnalysisBase();
  virtual ~FaceAnalysisBase();
  virtual void notifyData(DataStream *input);
  virtual void stop();

  // field helpers for face entries (values are normalized 0..1 like FaceDetector's)
  static bool has(DataGenericContainer *c, const char *k) { return c->hasProperty(k); }
  static double num(DataGenericContainer *c, const char *k, double def = 0);
  static void set(DataGenericContainer *c, const std::string &k, double v);
  static void setStr(DataGenericContainer *c, const std::string &k, const std::string &v);
  static void erase(DataGenericContainer *c, const std::string &k);

 protected:
  void applyFilter(cv::Mat &image);
  // frame: BGR, the module's own copy (draw markers into 'out' only when wanted;
  // out starts as frame). faces: this module's copy, edit it in place.
  virtual void analyze(const cv::Mat &frame, DataGenericList &faces, cv::Mat &out) = 0;

  int faces_in = 0;  // faces of the last frame, for statusText

 private:
  typedef std::shared_ptr<DataGenericList> ListPtr;
  static ListPtr copyList(const DataGenericList &src);
  void clearOut();

  DataStream *input_faces;
  DataStream *output_faces;
  SeqHistory<ListPtr> in_lists;
  int in_age = 1000;
  DataGenericList out_faces;
};

}  // namespace mantle
