
#include "moMirrorImageModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(MirrorImage, "native", "Mirror an image. Flip it around x or y axis or both.");

moMirrorImageModule::moMirrorImageModule() : moImageFilterModule(){

	MODULE_INIT();

	this->properties["mirrorAxis"] = new moProperty("x");
}

moMirrorImageModule::~moMirrorImageModule() {
}

int moMirrorImageModule::toCvType(const std::string &axis) {
	if ( axis == "x" )
		return 0;
	if ( axis == "y" )
		return 1;
	if ( axis == "both" )
		return -1;

	LOGM(MO_ERROR, "unsupported axis: " << axis);
	this->setError("Unsuported mirror axis");
	return 0;
}

void moMirrorImageModule::applyFilter(cv::Mat &image) {
	cv::flip(
		image,
		*this->output_buffer,
		this->toCvType(this->property("mirrorAxis").asString())
	);
}


