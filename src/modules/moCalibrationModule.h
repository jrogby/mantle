
#ifndef MO_Calibration_MODULE_H
#define MO_Calibration_MODULE_H

#include <vector>
#include "../moDataStream.h"
#include "../moDataGenericContainer.h"
#include "../moModule.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

class moCalibrationModule : public moModule {
public:
	moCalibrationModule();
	virtual ~moCalibrationModule();
	virtual void guiFeedback(const std::string& type, double x, double y);
	virtual void guiBuild();

	void notifyData(moDataStream *stream);
	void update();

	void start();
	void stop();
	void buildScreenPoints();
	void resetCalibration();
	void calibrate();
	bool calibrated;
	void notifyTriangulate();

private:
	moDataStream *input;
	moDataStream *output;
	moDataGenericList blobs;
	bool retriangulate;
	void triangulate();
	unsigned int active_point;
	unsigned int last_id;
	unsigned int last_finished_id;
	int current_duration;
	moPoint *current_touch;
	std::vector<moPoint> surfacePoints;
	std::map<int, moPoint> delaunayToScreen; // Changed from CvSubdiv2DPoint* to vertex ID
	cv::Rect rect;
	cv::Subdiv2D* subdiv; // Modern OpenCV C++ API
	void transformPoints();

	MODULE_INTERNALS();
};

#endif
