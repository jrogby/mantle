
#include <math.h>
#include <assert.h>
#include "moPeakFinderModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers

MODULE_DECLARE(PeakFinder, "native", "Finds the brightest pixels whose value lies between min_value and max_value and draws a box around up to max_peaks of them. Expects a 1-channel 8-bit image (e.g. from DistanceTransform); output is a black image with the peaks marked.");

moPeakFinderModule::moPeakFinderModule() : moImageFilterModule(){

	MODULE_INIT();

	// The minimum value a peak must have
	this->properties["min_value"] = new moProperty(0., "Only pixels brighter than this are considered");
	// The maximum value a peak may have
	this->properties["max_value"] = new moProperty(255., "Only pixels darker than this are considered");
	// The maximum number of peaks that you want. Takes the strongest peaks.
	// If this is set to 0, it returns all peaks.
	this->properties["max_peaks"] = new moProperty(1, "Maximum number of peaks to keep (0 = all)");
	// Avoid duplicate peaks that are close to each other.
	this->properties["merge_distance"] = new moProperty(4., "Distance (px) for merging peaks (currently unused)");
}

moPeakFinderModule::~moPeakFinderModule() {
}

bool _sort_pred(const doubleToPoint &left, const doubleToPoint &right) {
	return left.first > right.first;
}

bool _in(std::vector<int> &vec, int e) {
	for (unsigned int i = 0; i < vec.size(); i++) {
		if (vec[i] == e) return true;
	}
	return false;
}

void moPeakFinderModule::findRange(cv::Mat* src) {
	// Find all pixels whose value is between min_value and max_value
	// and consider it a peak.
	int height = src->rows;
	int width = src->cols;
	double min = this->property("min_value").asDouble();
	double max = this->property("max_value").asDouble();
	double cur_val;

	for (int i = 0; i < width; i++) {
		for (int j = 0; j < height; j++) {
			cur_val = static_cast<double>(src->at<uchar>(j, i));
			if ((min < cur_val) && (cur_val < max)) {
				doubleToPoint p;
				p.first = cur_val;
				p.second.x = i;
				p.second.y = j;
				this->peaks.push_back(p);
			}
		}
	}
}

void moPeakFinderModule::findMaxima() {
	// If the max_peaks option was set, we only give back the $max_peaks strongest peaks.
	unsigned int max_peaks = this->property("max_peaks").asInteger();
	if (max_peaks != 0 && max_peaks < this->peaks.size()) {
		std::sort(this->peaks.begin(), this->peaks.end(), _sort_pred);
		// We do so by erasing the weak peaks.
		this->peaks.erase(this->peaks.begin()+max_peaks, this->peaks.end());
	}
}

void moPeakFinderModule::drawPeaks() {
	// Draw the peaks that we've found so we can see if it makes sense
	*this->output_buffer = cv::Scalar(0, 0, 0);
	int radius = 5;
	for (unsigned int i = 0; i < this->peaks.size(); i++) {
		// Coordinate system is flipped
		cv::Point p1(cvRound(this->peaks[i].second.x-radius),
					 cvRound(this->peaks[i].second.y-radius));
		cv::Point p2(cvRound(this->peaks[i].second.x+radius),
					 cvRound(this->peaks[i].second.y+radius));
		cv::rectangle(*this->output_buffer, p1, p2, cv::Scalar(255, 255, 255));
	}
}

void moPeakFinderModule::applyFilter(cv::Mat &image) {
	this->peaks.clear();

	this->findRange(&image);
	this->findMaxima();
	this->drawPeaks();

	// Push the peaks as blobs
//	doubleToPoint peak;
//	CvSize size = src->size();
//	for (unsigned int i = 0; i < this->peaks.size(); i++) {
//		peak = peaks[i];
//		moDataGenericContainer *blob = new moDataGenericContainer();
//		blob->properties["type"] = new moProperty("blob");
//		blob->properties["x"] = new moProperty(peak.second.x / size.cols);
//		blob->properties["y"] = new moProperty(peak.second.y / size.rows);
//		// We interpret the peak's value as its dimensions
//		blob->properties["w"] = new moProperty(peak.first);
//		blob->properties["h"] = new moProperty(peak.first);
//		this->blobs->push_back(blob);
//	}
//	this->output_data->push(this->blobs);
}

