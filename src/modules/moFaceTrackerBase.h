#ifndef MO_FACETRACKER_BASE_H
#define MO_FACETRACKER_BASE_H

#include "../moDataGenericContainer.h"
#include "moImageFilterModule.h"
#include "moFaceUtils.h"

/*
 * Shared base for EyeTracker and MultiPersonTracker: tracking + gaze via
 * moFace::FaceTracker, common properties, and optional smooth markers.
 * Subclasses decide how many people to follow and what data to publish.
 */
class moFaceTrackerBase : public moImageFilterModule {
public:
	moFaceTrackerBase(bool multi);
	virtual ~moFaceTrackerBase();
	virtual void stop();
	virtual void notifyData(moDataStream *input);

	void requestCalibration() { this->calibrate_requested = true; }
	void requestCascadeReload() { this->cascades_loaded = false; }
	void requestReset() { this->reset_requested = true; }

protected:
	virtual void applyFilter(cv::Mat &image);
	// called once per frame with the people to publish (confirmed + visible)
	virtual void publish(const std::vector<const moFace::TrackedFace *> &people, const cv::Size &frame) = 0;
	virtual std::string markerTitle() = 0;

	virtual moFace::TrackerConfig readConfig();
	// optional built-in detector used when no 'faces' input is connected
	// (return true if it ran, even with zero faces)
	virtual bool detectFaces(const cv::Mat &color, std::vector<moFace::ExternalFace> &out) { return false; }
	// called after tracking, before publish/draw (e.g. landmark-based eyes)
	virtual void postTrack(const cv::Mat &color, const cv::Mat &gray, const moFace::TrackerConfig &cfg,
	                       bool calibrate, const std::vector<moFace::ExternalFace> *ext) {}
	void clearData();
	moDataGenericContainer *newContainer(const moFace::TrackedFace &p, const cv::Size &frame);

	bool multi;
	moFace::FaceTracker tracker;
	bool cascades_loaded;
	volatile bool calibrate_requested;
	volatile bool reset_requested;

	moDataGenericList data;
	moDataStream *output_data;
	moDataStream *output_source;   // NULL unless a subclass declares it
	moDataStream *input_faces;     // optional face data from e.g. FaceDetector
	struct InFace { cv::Rect2f box; bool has_eyes; cv::Point2f eye[2]; bool has_nose; cv::Point2f nose, mouth[2]; };  // normalized 0..1
	std::vector<InFace> in_faces;
	bool in_faces_valid;
	int in_faces_age;              // frames since the last face data arrived
	cv::Mat source;
};

#endif
