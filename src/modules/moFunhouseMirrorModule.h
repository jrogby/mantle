#ifndef MO_FUNHOUSEMIRROR_MODULE_H
#define MO_FUNHOUSEMIRROR_MODULE_H

#include "moFaceFxBase.h"

/* Fun: liquify warps attached to the face. See moFunhouseMirrorModule.cpp. */
class moFunhouseMirrorModule : public moFaceFxBase {
public:
	moFunhouseMirrorModule();
	virtual ~moFunhouseMirrorModule();
	virtual void stop();

protected:
	struct Lens {
		enum Type { BULGE, SWIRL, SQUEEZE, RIPPLE, SHIFT } type = BULGE;
		cv::Point2f c;
		float r = 1, a = 1, phase = 0, wave = 1;
		cv::Point2f shift;
	};
	struct Smooth {
		bool has = false, closed = false, wob_init = false;
		cv::Point2f center, eye[2], mouth, vel, wob, wob_v;
		float unit = 10;
	};
	virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
	std::map<int, Smooth> smooth;
	int mode_index;

	MODULE_INTERNALS();
};

#endif
