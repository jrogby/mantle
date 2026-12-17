
#include <string>

#include "Log.h"
#include "Factory.h"

namespace mantle {

#define REGISTER_MODULE(name)                       \
  extern Module *factory_create_##name();           \
  LOG(MANTLE_DEBUG, "register <" #name "> module"); \
  Factory::getInstance()->registerModule(#name, factory_create_##name);

LOG_DECLARE("Factory");

static Factory *instance = nullptr;

// Old module names: pipelines and slots saved with them still load
struct Renamed {
  std::string name;
  std::vector<std::pair<std::string, std::string>> settings;  // what makes the new module do the same
};
static const std::map<std::string, Renamed> RENAMED = {
    {"Amplify", {"Levels", {{"amplification", "0.2"}}}},
    {"BinaryMask", {"Mask", {}}},
    {"Calibration", {"BlobCalibration", {}}},
    {"Dilate", {"Morphology", {{"operation", "dilate"}}}},
    {"EqualizeHist", {"Levels", {{"equalize", "true"}}}},
    {"Erode", {"Morphology", {{"operation", "erode"}}}},
    {"GrayScale", {"ColorSpace", {}}},
    {"GreedyBlobTracker", {"BlobTrackerGreedy", {}}},
    {"Highpass", {"Blur", {{"filter", "highpass"}, {"size", "2"}}}},
    {"Hsv", {"ColorRange", {{"space", "hsv"}}}},
    {"Invert", {"Levels", {{"invert", "true"}}}},
    {"Justify", {"BlobJustify", {}}},
    {"MirrorImage", {"Transform", {{"mirrorAxis", "x"}}}},
    {"MunkresBlobTracker", {"BlobTrackerMunkres", {}}},
    {"Roi", {"Transform", {{"left", "20"}, {"top", "10"}, {"width", "200"}, {"height", "100"}}}},
    {"Smooth", {"Blur", {}}},
    {"YCrCbThreshold", {"ColorRange", {{"space", "ycrcb"}}}},
};

void Factory::init() {
  // Keep the alphabetical order when adding new modules!
  REGISTER_MODULE(BackgroundSubtract);
  REGISTER_MODULE(BlobCalibration);
  REGISTER_MODULE(BlobFinder);
  REGISTER_MODULE(BlobJustify);
  REGISTER_MODULE(BlobTrackerGreedy);
  REGISTER_MODULE(BlobTrackerMunkres);
  REGISTER_MODULE(Blur);
  REGISTER_MODULE(Camera);
  REGISTER_MODULE(Canny);
  REGISTER_MODULE(ColorRange);
  REGISTER_MODULE(ColorSpace);
  REGISTER_MODULE(Combine);
  REGISTER_MODULE(DistanceTransform);
  REGISTER_MODULE(Dump);
  REGISTER_MODULE(EyeTracker);
  REGISTER_MODULE(EyeTracker2);
  REGISTER_MODULE(FaceDetector);
  REGISTER_MODULE(FaceLandmarks);
  REGISTER_MODULE(FaceMesh);
  REGISTER_MODULE(FiducialFinder);
  REGISTER_MODULE(FingerTipFinder);
  REGISTER_MODULE(HeadPose);
  REGISTER_MODULE(HuObjectFinder);
  REGISTER_MODULE(Image);
  REGISTER_MODULE(ImageDisplay);
  REGISTER_MODULE(VideoWriter);
  REGISTER_MODULE(InfoOverlay);
  REGISTER_MODULE(GpuTransform);
  REGISTER_MODULE(ProxyComposite);
  REGISTER_MODULE(ToneMap);
  REGISTER_MODULE(Mask);
  REGISTER_MODULE(Levels);
  REGISTER_MODULE(Morphology);
  REGISTER_MODULE(MultiPersonTracker);
  REGISTER_MODULE(LaserEyes);
  REGISTER_MODULE(ThermalScan);
  REGISTER_MODULE(NeonGaze);
  REGISTER_MODULE(FunhouseMirror);
  REGISTER_MODULE(AsciiMirror);
  REGISTER_MODULE(Disguise);
  REGISTER_MODULE(GazeShooter);
  REGISTER_MODULE(ParticleMirror);
  REGISTER_MODULE(FaceRestore);
  REGISTER_MODULE(FaceAge);
  REGISTER_MODULE(FaceWarp);
  REGISTER_MODULE(FaceTexture);
  REGISTER_MODULE(FaceEdit);
  REGISTER_MODULE(SuperResolution);
  REGISTER_MODULE(FaceMask);
  REGISTER_MODULE(FaceSwap);
  REGISTER_MODULE(PeakFinder);
  REGISTER_MODULE(Threshold);
  REGISTER_MODULE(Transform);
  REGISTER_MODULE(Tuio);
  REGISTER_MODULE(Tuio2);
  REGISTER_MODULE(Video);
  REGISTER_MODULE(VRFaceRewarp);
  REGISTER_MODULE(VRFaceUnwarp);
  //DoNotRemoveThisComment
  LOG(MANTLE_INFO, "registered " << Factory::getInstance()->list().size() << " modules");
}

void Factory::cleanup() { delete instance; }

Factory::Factory() {}

Factory::~Factory() {}

Factory *Factory::getInstance() {
  if(instance == nullptr) instance = new Factory();
  return instance;
}

void Factory::registerModule(const std::string &name, FactoryCreateCallback callback) { this->database[name] = callback; }

Module *Factory::create(const std::string &name) {
  std::string sname = std::string(name);

  if(sname.size() > 6 && sname.substr(sname.length() - 6, 6) == "Module") sname = sname.substr(0, sname.length() - 6);

  auto renamed = RENAMED.find(sname);
  if(renamed != RENAMED.end()) sname = renamed->second.name;

  std::map<std::string, FactoryCreateCallback>::iterator it;
  it = this->database.find(sname);
  if(it == this->database.end()) return nullptr;
  Module *m = (it->second)();
  if(m == nullptr) return nullptr;
  m->captureDefaults();
  if(renamed != RENAMED.end())
    for(const auto &s : renamed->second.settings) m->property(s.first).set(s.second);
  return m;
}

std::vector<std::string> Factory::list() {
  std::vector<std::string> l;
  std::map<std::string, FactoryCreateCallback>::iterator it;
  for(it = this->database.begin(); it != this->database.end(); it++) l.push_back(it->first);
  return l;
}

}  // namespace mantle
