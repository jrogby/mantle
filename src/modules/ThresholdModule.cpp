
#include <assert.h>
#include "ThresholdModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(
    Threshold, "native",
    "Converts a grayscale image to a binary image: pixels above 'threshold' become white (255), others black, or uses adaptive "
    "thresholding against the local mean. Expects a 1-channel image and stops with an error otherwise; typically followed by BlobFinder.");
MODULE_CLASSIFY(Threshold, "filter", "cpu", "filter");

ThresholdModule::ThresholdModule() : ImageFilterModule() {
  MODULE_INIT();

  // declare properties
  this->properties["threshold"] = new Property(50, "Threshold value 0-255 (adaptive: offset above local mean)");
  this->properties["threshold"]->setMin(0);
  this->properties["threshold"]->setMax(255);
  this->properties["adaptive"] = new Property(false, "Compare each pixel to its neighborhood instead of a fixed value");
  this->properties["block_size"] =
      new Property(21, "Neighborhood size (px, odd) for adaptive threshold");  // size fo neighbor hood to compare to for adaptive threshold

  this->properties["mode"] = new Property("mean", "Adaptive method: mean or gaussian weighted neighborhood");
  this->properties["mode"]->setChoices("mean;gaussian");

  this->properties["type"] = new Property("binary", "Threshold type; adaptive supports only binary and binary_inv");
  this->properties["type"]->setChoices("binary;binary_inv;trunc;tozero;tozero_inv");

  // Register filter parameters for auto-reprocessing
  this->addFilterParameter("threshold");
  this->addFilterParameter("adaptive");
  this->addFilterParameter("block_size");
  this->addFilterParameter("mode");
  this->addFilterParameter("type");

  // change the input/output type
  this->setInputType(0, "cv::Mat");
  this->setOutputType(0, "cv::Mat");
}

ThresholdModule::~ThresholdModule() {}

void ThresholdModule::stop() {
  ImageFilterModule::stop();

  if(this->output_buffer != nullptr) {
    delete this->output_buffer;
    this->output_buffer = nullptr;
    this->output_buffer = nullptr;
  }
}

int ThresholdModule::getCvType(const std::string &filter) {
  if(filter == "binary") return cv::THRESH_BINARY;
  if(filter == "binary_inv") return cv::THRESH_BINARY_INV;
  if(filter == "trunc") return cv::THRESH_TRUNC;
  if(filter == "tozero") return cv::THRESH_TOZERO;
  if(filter == "tozero_inv") return cv::THRESH_TOZERO_INV;

  LOGM(MANTLE_ERROR, "Unsupported filter type: ");
  this->setError("Unsupported filter type");
  return 0;
}

int ThresholdModule::getCvAdaptativeType(const std::string &filter) {
  if(filter == "binary") return cv::THRESH_BINARY;
  if(filter == "binary_inv") return cv::THRESH_BINARY_INV;

  LOGM(MANTLE_ERROR, "Unsupported filter type: ");
  this->setError("Unsupported filter type");
  return 0;
}

int ThresholdModule::getCvMode(const std::string &filter) {
  if(filter == "mean") return cv::ADAPTIVE_THRESH_MEAN_C;
  if(filter == "gaussian") return cv::ADAPTIVE_THRESH_GAUSSIAN_C;

  LOGM(MANTLE_ERROR, "Unsupported filter type: ");
  this->setError("Unsupported filter type");
  return 0;
}

void ThresholdModule::applyFilter(cv::Mat &image) {
  if(image.channels() != 1) {
    this->setError("Threshold input image must be a single channel binary image.");
    this->stop();
    return;
  }

  if(this->property("adaptive").asBool()) {
    int block_size = this->property("block_size").asInteger();

    //block size needs to be even (safeguard here)
    if(block_size % 2 == 0) { block_size++; }

    cv::adaptiveThreshold(
        image, *this->output_buffer,
        255.0,  //max value is output of where threshold was passed
        this->getCvMode(this->property("mode").asString()), this->getCvAdaptativeType(this->property("type").asString()), block_size,
        this->property("threshold").asDouble() *
            -1  //other way around on adpative, pass if src > (AVRG(block) - this arg)...so pixel pass if brighter than average neighboorhood + thresh (-1* -thresh)
    );
  } else {
    cv::threshold(image, *this->output_buffer, this->property("threshold").asDouble(),
                  255.0,  //max value is output of where threshold was passed
                  this->getCvType(this->property("type").asString()));
  }
}

}  // namespace mantle
