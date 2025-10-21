
#ifndef MO_IMAGE_FILTER_MODULE_H
#define MO_IMAGE_FILTER_MODULE_H

#include <string>
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility
#include "../moModule.h"
#include "../moDataStream.h"

class moImageFilterModule : public moModule {

public:
	moImageFilterModule();
	virtual ~moImageFilterModule();

	virtual void notifyData(moDataStream *source);
	virtual void update();
	virtual void stop();

protected:
	moDataStream* input;
	moDataStream* output;
	moDataStream* output_dispatcher;
	cv::Mat* output_buffer;

	virtual void applyFilter(cv::Mat &image)=0;
	virtual void allocateBuffers();
	virtual bool needBufferAllocation();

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
