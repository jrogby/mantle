#ifndef MO_PARTICLEMIRROR_MODULE_H
#define MO_PARTICLEMIRROR_MODULE_H

#include "moFaceFxBase.h"

/* Fun: the picture as living particles that react to gaze, motion and blinks. See moParticleMirrorModule.cpp. */
class moParticleMirrorModule : public moFaceFxBase {
public:
	moParticleMirrorModule();
	virtual ~moParticleMirrorModule();
	virtual void stop();

protected:
	struct Dot { cv::Point2f home, p, v; };
	struct Prev { bool has = false, closed = false; cv::Point2f center, vel, spot; };
	virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
	std::vector<Dot> dots;
	std::map<int, Prev> people_prev;
	int grid_w = 0;

	MODULE_INTERNALS();
};

#endif
