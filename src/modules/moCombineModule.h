
#ifndef MO_COMBINE_H
#define MO_COMBINE_H

#include "../moModule.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

class moDataStream;

class moCombineModule : public moModule {
public:
	moCombineModule();
	virtual ~moCombineModule();

	virtual void notifyData(moDataStream *input);

	void update();

private:
	moDataStream *input1;
	moDataStream *input2;
	moDataStream *output;
	cv::Mat*output_buffer;
	cv::Mat*split;

	MODULE_INTERNALS();
};

#endif

