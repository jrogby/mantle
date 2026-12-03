#ifndef MO_FACEDETECTOR_MODULE_H
#define MO_FACEDETECTOR_MODULE_H

#include <vector>
#include "../moDataGenericContainer.h"
#include "moImageFilterModule.h"
#include <opencv2/objdetect/face.hpp>
#include "moOnnxModel.h"

/*
 * Fast multi-face detector (YuNet or SCRFD CNN via ONNX Runtime/CoreML or OpenCV) with 5 facial
 * landmarks per face. Feeds EyeTracker / MultiPersonTracker through their
 * "faces" input. See moFaceDetectorModule.cpp for outputs and fields.
 */
class moFaceDetectorModule : public moImageFilterModule {
public:
	moFaceDetectorModule();
	virtual ~moFaceDetectorModule();
	virtual void stop();

	void requestModelReload() { this->model_loaded = false; }
	void applyPreset();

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
	// YuNet / SCRFD through moOnnxModel: same Nx15 rows as cv::FaceDetectorYN::detect
	// (x, y, w, h, 5 landmarks x/y, score), in the coordinates of 'img'
	void detectOnnx(const cv::Mat &img, cv::Mat &out);
	void decodeYuNet(std::map<std::string, cv::Mat> &o, int S, double s, float score_th,
	                 std::vector<cv::Rect2d> &boxes, std::vector<float> &scores, std::vector<std::vector<float> > &rows);
	void decodeScrfd(std::map<std::string, cv::Mat> &o, int S, double s, float score_th,
	                 std::vector<cv::Rect2d> &boxes, std::vector<float> &scores, std::vector<std::vector<float> > &rows);

	cv::Ptr<cv::FaceDetectorYN> detector;   // backend "opencv"
	moOnnxModel net;                         // YuNet on other backends, SCRFD always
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
