
#include "moDumpModule.h"
#include "../moDataStream.h"
#include "../moDataGenericContainer.h"
#include "../moLog.h"
#include "../moModule.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(Dump, "native", "Dump all data informations in console");

moDumpModule::moDumpModule() : moModule(MO_MODULE_INPUT) {
	this->stream = NULL;
	this->declareInput(0, &this->stream, new moDataStreamInfo(
			"data", "*", "Show any data input in text format"));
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
		 stream->getFormat() == "trackedblob" ) {
		moDataGenericList *list = static_cast<moDataGenericList*>(stream->getData());
		LOG(MO_INFO, " `- " << stream->getFormat() << " size=" << list->size());
	}
}

