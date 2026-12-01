#ifndef MO_DISGUISE_MODULE_H
#define MO_DISGUISE_MODULE_H

#include "moFaceFxBase.h"

/* Fun: drawn AR disguises that follow the head. See moDisguiseModule.cpp. */
class moDisguiseModule : public moFaceFxBase {
public:
	moDisguiseModule();
	virtual ~moDisguiseModule();
	virtual void stop();

protected:
	struct State { bool has = false, closed = false; int outfit = 0; };
	virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
	void drawOutfit(cv::Mat &frame, cv::Mat &overlay, cv::Mat &light, int outfit, const Person &p, double t);
	std::map<int, State> state;

	MODULE_INTERNALS();
};

#endif
