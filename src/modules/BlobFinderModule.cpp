
#include <assert.h>
#include "BlobFinderModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(
    BlobFinder, "native",
    "Finds connected white regions (contours) in a binary image and outputs one blob per region whose bounding box area is between "
    "min_size and max_size. Expects a 1-channel binary image (e.g. after Threshold); the image output shows the filled contours.");
MODULE_CLASSIFY(BlobFinder, "detection", "cpu", "blobs");

BlobFinderModule::BlobFinderModule() : ImageFilterModule() {
  MODULE_INIT();

  this->output_data = new DataStream("blob");
  this->declareOutput(1, &this->output_data, new DataStreamInfo("data", "blob", "List of blobs: x, y (center, 0..1), width, height (px)"));
  this->blobs = new DataGenericList();

  // findContours works with single channel images
  this->setInputType(0, "cv::Mat");

  this->properties["min_size"] = new Property(2 * 2, "Minimum blob bounding box area in pixels");
  this->properties["max_size"] = new Property(50 * 50, "Maximum blob bounding box area in pixels");
}

BlobFinderModule::~BlobFinderModule() { delete this->blobs; }

void BlobFinderModule::clearBlobs() {
  DataGenericList::iterator it;
  for(it = this->blobs->begin(); it != this->blobs->end(); it++) delete (*it);
  this->blobs->clear();
}

void BlobFinderModule::applyFilter(cv::Mat &image) {
  this->clearBlobs();
  image.copyTo(*this->output_buffer);

  // Find contours using OpenCV C++ API
  std::vector<std::vector<cv::Point>> contours;
  std::vector<cv::Vec4i> hierarchy;
  cv::findContours(*this->output_buffer, contours, hierarchy, cv::RETR_CCOMP, cv::CHAIN_APPROX_SIMPLE);

  // Draw contours on output buffer
  cv::drawContours(*this->output_buffer, contours, -1, cv::Scalar(255, 255, 255), cv::FILLED, cv::LINE_8, hierarchy, 100);

  // Consider each contour a blob and extract the blob infos from it.
  int size = 0;
  int min_size = this->property("min_size").asInteger();
  int max_size = this->property("max_size").asInteger();

  for(size_t i = 0; i < contours.size(); i++) {
    cv::Rect rect = cv::boundingRect(contours[i]);
    size = rect.width * rect.height;

    if((size >= min_size) && (size <= max_size)) {
      DataGenericContainer *blob = new DataGenericContainer();
      blob->properties["implements"] = new Property("pos,size");
      blob->properties["x"] = new Property((rect.x + rect.width / 2) / (double)this->output_buffer->cols);
      blob->properties["y"] = new Property((rect.y + rect.height / 2) / (double)this->output_buffer->rows);
      blob->properties["width"] = new Property(rect.width);
      blob->properties["height"] = new Property(rect.height);
      this->blobs->push_back(blob);
    }
  }

  this->output_data->push(this->blobs);
}

}  // namespace mantle
