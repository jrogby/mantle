#ifndef MO_THERMALSCAN_MODULE_H
#define MO_THERMALSCAN_MODULE_H

#include "moFaceFxBase.h"

/* Fun: false-colour thermal view with target lock-on HUD. See moThermalScanModule.cpp. */
class moThermalScanModule : public moFaceFxBase {
public:
	moThermalScanModule();
	virtual ~moThermalScanModule();
	virtual void stop();

protected:
	struct Target {
		bool has = false;
		cv::Rect2f box;
		float lock = 0;
	};
	virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
	std::map<int, Target> targets;

	MODULE_INTERNALS();
};

#endif
