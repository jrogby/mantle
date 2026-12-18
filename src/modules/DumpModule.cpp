
#include "DumpModule.h"
#include "../DataStream.h"
#include "../DataGenericContainer.h"
#include "../Log.h"
#include "../Module.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(Dump, "native",
               "Debug sink that logs every incoming data packet to the console: image size, channels and depth for images, or the number "
               "of items for blob/trackedblob lists. Accepts any stream type.");
MODULE_CLASSIFY(Dump, "output", "cpu", "");

DumpModule::DumpModule() : Module(MANTLE_MODULE_INPUT) {
  this->stream = nullptr;
  this->declareInput(0, &this->stream, new DataStreamInfo("data", "*", "Any stream (image or blob list) to log"));
}

DumpModule::~DumpModule() {}

void DumpModule::update() {}

void DumpModule::notifyData(DataStream *stream) {
  LOG(MANTLE_INFO, "stream<" << stream << ">, type=" << stream->getFormat() << ", observers=" << stream->getObserverCount());
  if(stream->getFormat() == "cv::Mat") {
    cv::Mat *img = static_cast<cv::Mat *>(stream->getData());
    LOG(MANTLE_INFO, " `- Image size=" << img->cols << "x" << img->rows << ", channels=" << img->channels() << ", depth=" << img->depth());
    return;
  }

  if(stream->getFormat() == "blob" || stream->getFormat() == "trackedblob" || stream->getFormat() == "face" ||
     stream->getFormat() == "gaze") {
    DataGenericList *list = static_cast<DataGenericList *>(stream->getData());
    LOG(MANTLE_INFO, " `- " << stream->getFormat() << " size=" << list->size());
  }
}

}  // namespace mantle
