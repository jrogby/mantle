
#include <string>

#include "Log.h"
#include "Factory.h"

namespace movid {

#define REGISTER_MODULE(name) \
	extern Module* factory_create_##name(); \
	LOG(MO_DEBUG, "register <" #name "> module"); \
	Factory::getInstance()->registerModule(#name, factory_create_##name);

LOG_DECLARE("Factory");

static Factory *instance = NULL;

void Factory::init() {
	// Keep the alphabetical order when adding new modules!
	REGISTER_MODULE(Amplify);
	REGISTER_MODULE(BackgroundSubtract);
	REGISTER_MODULE(BinaryMask);
	REGISTER_MODULE(BlobFinder)
	// TODO: Re-enable after migration to cv::Mat is complete
	REGISTER_MODULE(Calibration);
	REGISTER_MODULE(Camera);
	REGISTER_MODULE(Canny);
	REGISTER_MODULE(Combine);
	REGISTER_MODULE(Dilate);
	REGISTER_MODULE(DistanceTransform);
	REGISTER_MODULE(Dump);
	REGISTER_MODULE(Erode);
	REGISTER_MODULE(EqualizeHist);
	REGISTER_MODULE(EyeTracker);
	REGISTER_MODULE(EyeTracker2);
	REGISTER_MODULE(FaceDetector);
	// TODO: Re-enable after migration to cv::Mat is complete
	REGISTER_MODULE(FiducialFinder);
	REGISTER_MODULE(FingerTipFinder);
	REGISTER_MODULE(GrayScale);
	REGISTER_MODULE(GreedyBlobTracker);
	REGISTER_MODULE(Highpass);
	REGISTER_MODULE(Hsv);
	// TODO: Re-enable after migration to cv::Mat is complete
	REGISTER_MODULE(HuObjectFinder);
	REGISTER_MODULE(Image);
	REGISTER_MODULE(ImageDisplay);
	REGISTER_MODULE(VideoWriter);
	REGISTER_MODULE(Invert);
	REGISTER_MODULE(Justify);
	REGISTER_MODULE(Mask);
	REGISTER_MODULE(MirrorImage);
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
	REGISTER_MODULE(FaceMask);
	REGISTER_MODULE(FaceSwap);
	REGISTER_MODULE(MunkresBlobTracker);
	REGISTER_MODULE(PeakFinder);
	REGISTER_MODULE(Roi);
	REGISTER_MODULE(Smooth);
	REGISTER_MODULE(Threshold);
	REGISTER_MODULE(Tuio);
	REGISTER_MODULE(Tuio2);
	REGISTER_MODULE(Video);
	REGISTER_MODULE(YCrCbThreshold);
    //DoNotRemoveThisComment
	LOG(MO_INFO, "registered " << Factory::getInstance()->list().size() << " modules");
}

void Factory::cleanup() {
	delete instance;
}

Factory::Factory() {
}

Factory::~Factory() {
}

Factory *Factory::getInstance() {
	if ( instance == NULL )
		instance = new Factory();
	return instance;
}

void Factory::registerModule(const std::string &name, FactoryCreateCallback callback) {
	this->database[name] = callback;
}

Module *Factory::create(const std::string &name) {
	std::string sname = std::string(name);

	// for easier creation, remove the ot at start
	if ( sname.size() > 2 && sname.substr(0, 2) == "mo" )
		sname =	sname.substr(2, sname.length() - 2);
	if ( sname.size() > 6 && sname.substr(sname.length() - 6, 6) == "Module" )
		sname = sname.substr(0, sname.length() - 6);

	std::map<std::string, FactoryCreateCallback>::iterator it;
	it = this->database.find(sname);
	if ( it == this->database.end() )
		return NULL;
	return (it->second)();
}

std::vector<std::string> Factory::list() {
	std::vector<std::string> l;
	std::map<std::string, FactoryCreateCallback>::iterator it;
	for ( it = this->database.begin(); it != this->database.end(); it++ )
		l.push_back(it->first);
	return l;
}

}  // namespace movid
