
#ifndef MO_COMBINE_H
#define MO_COMBINE_H

#include "../moModule.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

class moDataStream;

class moBinaryMaskModule : public moModule {
public:
	moBinaryMaskModule();
	virtual ~moBinaryMaskModule();

	virtual void notifyData(moDataStream *input);

	void update();

private:
	moDataStream *input;
	moDataStream *mask;
	moDataStream *output;
	cv::Mat*output_buffer;
	cv::Mat*split;

	MODULE_INTERNALS();
};

#endif

