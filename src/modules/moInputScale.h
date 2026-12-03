#ifndef MO_INPUT_SCALE_H
#define MO_INPUT_SCALE_H

/*
 * Shared "scale" property for source modules (Camera, Video, Image):
 * downscale frames at the source so the whole pipeline processes fewer pixels.
 */

#include <string>
#include "moOpenCVCompat.h"
#include "../moProperty.h"

#define MO_INPUT_SCALE_CHOICES "100%;50%;25%"

static inline moProperty *moInputScaleProperty() {
	moProperty *p = new moProperty("100%", "Downscale frames at the source for faster processing (100%, 50% or 25%)");
	p->setChoices(MO_INPUT_SCALE_CHOICES);
	return p;
}

static inline double moInputScaleFactor(const std::string &v) {
	if ( v.compare(0, 2, "50") == 0 || v == "0.5" ) return 0.5;
	if ( v.compare(0, 2, "25") == 0 || v == "0.25" ) return 0.25;
	return 1.0;
}

// dst = src scaled (shares src's data when the factor is 1)
static inline void moInputScale(const cv::Mat &src, cv::Mat &dst, double f) {
	if ( f >= 1.0 || src.empty() ) {
		dst = src;
		return;
	}
	cv::resize(src, dst, cv::Size(), f, f, cv::INTER_AREA);
}

#endif
