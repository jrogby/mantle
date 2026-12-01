
#include "moDumpModule.h"
#include "../moDataStream.h"
#include "../moDataGenericContainer.h"
#include "../moLog.h"
#include "../moModule.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers

MODULE_DECLARE(Dump, "native", "Debug sink that logs every incoming data packet to the console: image size, channels and depth for images, or the number of items for blob/trackedblob lists. Accepts any stream type.");

moDumpModule::moDumpModule() : moModule(MO_MODULE_INPUT) {
	this->stream = NULL;
	this->declareInput(0, &this->stream, new moDataStreamInfo(
			"data", "*", "Any stream (image or blob list) to log"));
}

moDumpModule::~moDumpModule() {
}

void moDumpModule::update() {
}

void moDumpModule::notifyData(moDataStream *stream) {
	LOG(MO_INFO, "stream<" << stream << ">, type=" << stream->getFormat() << ", observers=" << stream->getObserverCount());
	if ( stream->getFormat() == "cv::Mat" ) {
		cv::Mat *img = static_cast<cv::Mat *>(stream->getData());
		LOG(MO_INFO, " `- Image size=" << img->cols << "x" << img->rows \
			<< ", channels=" << img->channels() \
			<< ", depth=" << img->depth());
		return;
	}

	if ( stream->getFormat() == "blob" ||
		 stream->getFormat() == "trackedblob" ||
		 stream->getFormat() == "face" ||
		 stream->getFormat() == "gaze" ) {
		moDataGenericList *list = static_cast<moDataGenericList*>(stream->getData());
		LOG(MO_INFO, " `- " << stream->getFormat() << " size=" << list->size());
	}
}

