#ifndef MO_FACEMASK_MODULE_H
#define MO_FACEMASK_MODULE_H

#include "moFaceFxBase.h"

/*
 * FaceMask: per-face soft masks (box and/or ONNX occlusion model) in frame
 * space, e.g. to keep hands/hair when pasting restored faces.
 * See moFaceMaskModule.cpp.
 */
class moFaceMaskModule : public moFaceFxBase {
public:
	moFaceMaskModule();
	virtual ~moFaceMaskModule();
	virtual void stop();

	void requestModelReload() { this->model_loaded = false; }
	void applyPreset();

protected:
	virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
	void loadModel();
	cv::Mat boxMask(int size);
	cv::Mat occlusionMask(const cv::Mat &crop);

	moOnnxModel net;
	bool model_loaded;
	moDataStream *output_mask;
	cv::Mat mask;        // published mask, 8UC1 frame size

	MODULE_INTERNALS();
};

#endif
