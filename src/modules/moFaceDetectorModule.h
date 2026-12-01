#ifndef MO_FACEDETECTOR_MODULE_H
#define MO_FACEDETECTOR_MODULE_H

#include <vector>
#include "../moDataGenericContainer.h"
#include "moImageFilterModule.h"
#include <opencv2/objdetect/face.hpp>

/*
 * Fast multi-face detector (YuNet CNN via cv::FaceDetectorYN) with 5 facial
 * landmarks per face. Feeds EyeTracker / MultiPersonTracker through their
 * "faces" input. See moFaceDetectorModule.cpp for outputs and fields.
 */
class moFaceDetectorModule : public moImageFilterModule {
public:
	moFaceDetectorModule();
	virtual ~moFaceDetectorModule();
	virtual void stop();

	void requestModelReload() { this->model_loaded = false; }

protected:
	struct Face {
		int id;
		int age;
		int missed;
		float score;
		cv::Rect2f box;          // smoothed, full-resolution pixels
		cv::Point2f lm[5];       // smoothed (for markers): eye (image-left), eye (image-right), nose, mouth L, mouth R
		cv::Point2f lm_raw[5];   // this frame's landmarks (published: no lag for eye crops)
	};

	void applyFilter(cv::Mat &image);
	void loadModel();
	void clearFaces();
	void track(const std::vector<Face> &detections);

	cv::Ptr<cv::FaceDetectorYN> detector;
	bool model_loaded;
	cv::Size detector_size;
	std::vector<Face> tracked;
	int next_id;

	moDataGenericList faces;
	moDataStream *output_faces;
	moDataStream *output_source;
	moDataStream *output_mask;
	cv::Mat source;
	cv::Mat mask;

	MODULE_INTERNALS();
};

#endif
