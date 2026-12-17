// The merged image filters (ColorSpace, Levels, ...): run one image through a module

#include <memory>
#include "DataStream.h"
#include "Factory.h"
#include "Module.h"
#include "OpenCVCompat.h"
#include "Pipeline.h"
#include "Property.h"
#include "test.h"

using namespace mantle;

namespace {

using Settings = std::vector<std::pair<const char *, const char *>>;

cv::Mat filter(const char *name, const Settings &settings, cv::Mat image, cv::Mat mask = cv::Mat()) {
  DataStream in("cv::Mat"), in_mask("cv::Mat");
  std::unique_ptr<Module> m(Factory::getInstance()->create(name));
  for(const auto &s : settings) m->property(s.first).set(std::string(s.second));
  m->setInput(&in, 0);
  if(!mask.empty()) m->setInput(&in_mask, 1);
  m->start();
  if(!mask.empty()) in_mask.push(&mask);
  in.push(&image);
  m->poll();
  auto *out = static_cast<cv::Mat *>(m->getOutput(0)->getData());
  cv::Mat result = out ? out->clone() : cv::Mat();
  m->stop();
  m->setInput(nullptr, 0);
  if(!mask.empty()) m->setInput(nullptr, 1);
  return result;
}

cv::Mat gray(std::initializer_list<int> values) {
  cv::Mat m(1, (int)values.size(), CV_8UC1);
  int i = 0;
  for(int v : values) m.at<uchar>(0, i++) = (uchar)v;
  return m;
}

bool same(const cv::Mat &a, const cv::Mat &b) { return a.size() == b.size() && a.type() == b.type() && cv::norm(a, b, cv::NORM_INF) == 0; }

const cv::Mat red(4, 4, CV_8UC3, cv::Scalar(0, 0, 200));

}  // namespace

TEST(color_space_round_trip) {
  cv::Mat img(4, 4, CV_8UC3, cv::Scalar(40, 90, 200));
  for(const char *space : {"hsv", "ycrcb", "lab"}) {
    cv::Mat there = filter("ColorSpace", {{"to", space}}, img);
    CHECK(there.channels() == 3 && !same(there, img));
    cv::Mat back = filter("ColorSpace", {{"from", space}, {"to", "bgr"}}, there);
    CHECK(cv::norm(back, img, cv::NORM_INF) <= 4);
  }
  cv::Mat g = filter("ColorSpace", {}, img);
  CHECK(g.channels() == 1);
  CHECK(same(filter("ColorSpace", {}, g), g));  // gray stays gray
  CHECK(filter("ColorSpace", {{"to", "bgr"}}, g).channels() == 3);
}

TEST(color_range_through_red) {
  Settings wide = {{"smax", "255"}, {"hmin", "170"}, {"hmax", "10"}};
  CHECK(cv::countNonZero(filter("ColorRange", wide, red)) == 16);
  wide[2].second = "179";  // 170..179: red is hue 0
  CHECK(cv::countNonZero(filter("ColorRange", wide, red)) == 0);
}

TEST(levels_order) {
  CHECK(same(filter("Levels", {}, gray({10, 100, 200})), gray({10, 100, 200})));
  CHECK(same(filter("Levels", {{"amplification", "2"}, {"invert", "true"}}, gray({10, 100, 200})), gray({235, 55, 0})));
  CHECK(filter("Levels", {{"equalize", "true"}}, red).channels() == 3);
}

TEST(morphology_open_and_close) {
  cv::Mat speck = cv::Mat::zeros(9, 9, CV_8UC1);
  speck.at<uchar>(4, 4) = 255;
  CHECK(cv::countNonZero(filter("Morphology", {{"operation", "open"}}, speck)) == 0);
  CHECK(cv::countNonZero(filter("Morphology", {{"operation", "dilate"}}, speck)) == 9);
  cv::Mat hole = 255 - speck;
  CHECK(cv::countNonZero(filter("Morphology", {{"operation", "close"}}, hole)) == 81);
}

TEST(mask_from_input) {
  cv::Mat half = cv::Mat::zeros(2, 2, CV_8UC1);  // smaller, 1 channel: fitted to the image
  half.col(0).setTo(255);
  cv::Mat out = filter("Mask", {}, red, half);
  CHECK(out.type() == CV_8UC3);
  CHECK(out.at<cv::Vec3b>(0, 0) == cv::Vec3b(0, 0, 200));
  CHECK(out.at<cv::Vec3b>(0, 3) == cv::Vec3b(0, 0, 0));
}

TEST(transform_crops_then_flips) {
  CHECK(same(filter("Transform", {}, gray({1, 2, 3, 4})), gray({1, 2, 3, 4})));
  CHECK(same(filter("Transform", {{"left", "1"}, {"width", "2"}, {"mirrorAxis", "y"}}, gray({1, 2, 3, 4})), gray({3, 2})));
  CHECK(filter("Transform", {{"left", "99"}}, gray({1, 2})).total() == 1);  // outside: never empty
}

TEST(old_setting_names) {
  Pipeline p;
  CHECK(p.parseText("create FaceEdit edit\nset edit wait true\ncreate FaceAge age\nset age every_frame true\n"));
  for(const char *id : {"edit", "age"}) {
    CHECK(p.getModuleById(id)->property("every_frame").asBool());
    CHECK(p.getModuleById(id)->getProperties().count("wait") == 0);
  }
  p.clear();
}

TEST(old_module_names) {
  struct {
    const char *old_name, *name, *property, *value;
  } cases[] = {{"GrayScale", "ColorSpace", "to", "gray"},
               {"Hsv", "ColorRange", "space", "hsv"},
               {"YCrCbThreshold", "ColorRange", "space", "ycrcb"},
               {"Amplify", "Levels", "invert", "false"},
               {"Invert", "Levels", "invert", "true"},
               {"EqualizeHist", "Levels", "equalize", "true"},
               {"Erode", "Morphology", "operation", "erode"},
               {"Dilate", "Morphology", "operation", "dilate"},
               {"Smooth", "Blur", "filter", "median"},
               {"Highpass", "Blur", "filter", "highpass"},
               {"BinaryMask", "Mask", "filename", ""},
               {"Roi", "Transform", "width", "200"},
               {"MirrorImage", "Transform", "mirrorAxis", "x"}};
  for(const auto &c : cases) {
    std::unique_ptr<Module> m(Factory::getInstance()->create(c.old_name));
    CHECK(m != nullptr);
    if(m == nullptr) continue;
    CHECK(m->getName() == c.name);
    CHECK(m->property(c.property).asString() == c.value);
  }
  std::unique_ptr<Module> amplify(Factory::getInstance()->create("Amplify"));
  CHECK(amplify->property("amplification").asDouble() == 0.2);
}
