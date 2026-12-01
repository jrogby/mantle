
#ifndef MO_IMAGE_FILTER_MODULE_H
#define MO_IMAGE_FILTER_MODULE_H

#include <string>
#include "moOpenCVCompat.h" // OpenCV 5.x headers
#include "../moModule.h"
#include "../moDataStream.h"

// Thread-safe publish of an image to a stream: consumers copy the data under the
// stream lock, so swapping the Mat header under that lock means they never see a
// half-written frame (needed when the producer runs in its own thread).
static inline void moPublishMat(moDataStream *ds, cv::Mat &dst, const cv::Mat &src) {
	if ( ds ) ds->lock();
	dst = src;
	if ( ds ) ds->unlock();
}

class moImageFilterModule : public moModule {

public:
	moImageFilterModule();
	virtual ~moImageFilterModule();

	virtual void notifyData(moDataStream *source);
	virtual void update();
	virtual void stop();

	void setInputType(int n, const std::string &type);
	void setOutputType(int n, const std::string &type);
	void requestUpdate();

protected:
	moDataStream* input;
	moDataStream* output;
	moDataStream* output_dispatcher;
	cv::Mat* output_buffer;

	virtual void applyFilter(cv::Mat &image)=0;
	virtual void allocateBuffers();
	virtual bool needBufferAllocation();
	void addFilterParameter(const std::string &name);

	bool need_update;
};

class moImageFilterModule8 : public moImageFilterModule {
public:
	moImageFilterModule8();
	virtual ~moImageFilterModule8();

	virtual void allocateBuffers();
	virtual bool needBufferAllocation();

protected:
	moDataStream* output8;
};

#endif
