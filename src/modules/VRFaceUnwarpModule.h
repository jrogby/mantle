#pragma once

#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include "../Module.h"
#include "../Frame.h"
#include "../SeqHistory.h"
#include "../DataGenericContainer.h"
#include "../vr/Probe.h"
#include "../vr/Projection.h"
#include "OpenCVCompat.h"

namespace mantle {

class DataStream;

// Straight, upright views of the faces in VR video, packed into one atlas image
class VRFaceUnwarpModule : public Module {
 public:
  VRFaceUnwarpModule();
  virtual ~VRFaceUnwarpModule();

  virtual void notifyData(DataStream *source);
  virtual void update();
  virtual void stop();
  virtual std::string statusText();

  void lensEdited();  // property callback: a lens field changed by hand

 private:
  DataStream *in_frame, *in_faces;
  DataStream *out_atlas, *out_faces, *out_crops, *out_preview;

  std::mutex mtx;
  SeqHistory<FramePtr> frames;  // by frame number, waiting for their faces

  // one face as the detector reported it, in frame pixels
  struct Det {
    int id;
    cv::Rect2f box;
    bool has_lm;
    cv::Point2f lm[5];
    double score;
  };
  // smoothed view direction of a tracked face (in its eye's coordinates)
  struct Track {
    cv::Vec3d fwd, right;
    double fov;  // rad
    long seen;
  };
  std::map<int, Track> tracks;
  std::vector<Det> pending_faces;  // copied when they arrive (normalized coordinates)
  long pending_seq = 0;
  bool have_faces = false;
  long frame_no = 0;
  int cell_size = 0;     // current cell size (hysteresis)
  int small_frames = 0;  // frames the faces needed clearly less than cell_size

  // auto lens detection
  std::vector<cv::Mat> probe_frames;
  std::thread probe_thread;
  std::atomic<bool> probe_running{false}, probe_done{false};
  vr::ProbeResult probe_result;
  cv::Size probed_size;
  bool applying = false;  // writing detected values into the properties
  void probeTick(const FramePtr &f);
  void applyProbe();

  cv::Mat atlas;
  DataGenericList faces;
  vr::CropSetPtr crops;
  cv::Mat preview;
  int n_crops = 0;

  vr::Lens lensFromProperties();
  void readFaces(std::vector<Det> &out, double W, double H, long &seq);
  void buildCrops(vr::CropSet &s, const std::vector<Det> &dets);
  void publishFaces(const vr::CropSet &s, const std::vector<Det> &dets);
  void drawPreview(const vr::CropSet &s, const FramePtr &f);
  void clearFaces();

  MODULE_INTERNALS();
};

}  // namespace mantle
