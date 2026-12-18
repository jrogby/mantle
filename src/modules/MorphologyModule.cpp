#include "MorphologyModule.h"
#include "../Log.h"
#include "../Property.h"

namespace mantle {

MODULE_DECLARE(
    Morphology, "native",
    "Grows or shrinks bright regions with a 3x3 kernel. Works on any image, typically a binary image after Threshold: erode "
    "removes white specks, dilate fills dark holes and merges fragments; open and close do the same but keep the region's size.");
MODULE_CLASSIFY(Morphology, "filter", "cpu", "filter");

MorphologyModule::MorphologyModule() {
  MODULE_INIT();
  this->properties["operation"] =
      new Property("erode", "erode = shrink, dilate = grow, open = erode then dilate (specks), close = dilate then erode (holes)");
  this->properties["operation"]->setChoices("erode;dilate;open;close");
  this->properties["iterations"] = new Property(1, "Number of times the operation is applied");
  this->addFilterParameter("operation");
  this->addFilterParameter("iterations");
}

void MorphologyModule::applyFilter(cv::Mat &image) {
  std::string op = this->property("operation").asString();
  int type = op == "dilate" ? cv::MORPH_DILATE : op == "open" ? cv::MORPH_OPEN : op == "close" ? cv::MORPH_CLOSE : cv::MORPH_ERODE;
  cv::Mat kernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 3));
  cv::morphologyEx(image, *this->output_buffer, type, kernel, cv::Point(-1, -1), this->property("iterations").asInteger());
}

}  // namespace mantle
