#ifndef MO_ASCIIMIRROR_MODULE_H
#define MO_ASCIIMIRROR_MODULE_H

#include "moFaceFxBase.h"

/* Fun: live ASCII art / Matrix glyph rain. See moAsciiMirrorModule.cpp. */
class moAsciiMirrorModule : public moFaceFxBase {
public:
	moAsciiMirrorModule();
	virtual ~moAsciiMirrorModule();
	virtual void stop();

protected:
	struct Drop { float y = 0, speed = 10, len = 8; };
	virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
	void buildAtlas(int cell_h);

	std::vector<cv::Mat> atlas;   // glyph masks sorted by ink
	int cell_w, cell_h;
	std::vector<Drop> drops;
	std::map<int, bool> spots;    // per person: eyes closed last frame
	float glitch;

	MODULE_INTERNALS();
};

#endif
