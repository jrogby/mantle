#include "HuObjectFinderModule.h"

#include <math.h>

namespace mantle {

MODULE_DECLARE(HuObjectFinder, "native",
               "Recognizes previously registered object shapes in a binary image by comparing contours using Hu moments and bounding box "
               "size. Expects a 1-channel binary image; set 'register' to learn a new object. Outputs recognized objects (id, position, "
               "angle) and a mask image.");
MODULE_CLASSIFY(HuObjectFinder, "detection", "cpu", "blobs");

static void draw_box(cv::Mat &image, cv::RotatedRect box, bool filled = false) {
  cv::Point2f boxPoints[4];
  box.points(boxPoints);

  if(filled) {
    std::vector<cv::Point> pts;
    for(int i = 0; i < 4; i++) pts.push_back(cv::Point((int)boxPoints[i].x, (int)boxPoints[i].y));
    cv::fillConvexPoly(image, pts, cv::Scalar(0.));
  } else {
    for(int i = 0; i < 4; i++) {
      cv::line(image, cv::Point((int)boxPoints[i].x, (int)boxPoints[i].y),
               cv::Point((int)boxPoints[(i + 1) % 4].x, (int)boxPoints[(i + 1) % 4].y), cv::Scalar(255), 1, cv::LINE_AA);
    }
  }
}

void mohuobjectfindermodule_register_object(Property *property, void *userdata) {
  HuObjectFinderModule *module = static_cast<HuObjectFinderModule *>(userdata);
  assert(userdata != nullptr);
  if(module->contours_restored)
    // Simple trick. This is true only if applyFilter() has been called once.
    // We do this to prevent this callback to be fired when starting from dumped preset.
    module->stored_contours.push_back(std::vector<cv::Point>());
}

HuObjectFinderModule::HuObjectFinderModule() : ImageFilterModule() {
  MODULE_INIT();

  this->output_data = new DataStream("blob");
  this->declareOutput(1, &this->output_data, new DataStreamInfo("data", "blob", "List of objects: fiducial_id, x, y (0..1), angle (rad)"));

  this->mask = nullptr;
  this->output_mask = new DataStream("cv::Mat");
  this->declareOutput(2, &this->output_mask,
                      new DataStreamInfo("data", "cv::Mat", "Binary mask (1 channel): found objects black, rest white"));

  this->setInputType(0, "cv::Mat");
  this->setOutputType(0, "cv::Mat");

  // In order to prevent a clash with FiducialFinder's IDs, you can ask
  // HuObjectFinder to start counting objects at a certain ID.
  this->properties["min_id"] = new Property(MAX_FIDUCIALS + 1, "Id assigned to the first registered object");
  this->properties["max_size_difference"] = new Property(1500, "Max bounding box area difference (px) to accept a match");
  this->properties["max_match_score"] = new Property(0.5, "Max Hu-moment shape distance to accept a match (lower = stricter)");
  this->properties["min_area"] = new Property(150., "Min contour area (px) to consider");
  this->properties["min_area"]->setMin(0.0);
  this->properties["min_area"]->setMax(1000.0);
  // FIXME How to do a proper button?
  this->properties["register"] = new Property(false, "Store the next detected contour as a new object");
  this->properties["register"]->addCallback(mohuobjectfindermodule_register_object, this);
  this->properties["consider_holes"] = new Property(false, "Also match contours of holes inside objects");
  this->properties["consider_shape"] = new Property(true, "Require a shape match, not only a size match");
  this->properties["draw_bounding_box"] = new Property(true, "Draw the bounding box of found objects on the output image");
  this->contours_restored = false;
}

HuObjectFinderModule::~HuObjectFinderModule() {
  delete this->mask;
  this->clearRecognizedObjects();
  for(auto *item : this->published) delete item;
}

void HuObjectFinderModule::serializeContour(const std::vector<cv::Point> &cont) {
  // Serialize contour points as comma-separated x,y pairs separated by semicolons
  std::ostringstream oss;
  for(size_t i = 0; i < cont.size(); i++) {
    if(i > 0) oss << ";";
    oss << cont[i].x << "," << cont[i].y;
  }

  int cur_num = this->property("min_id").asInteger() + this->stored_contours.size();
  std::ostringstream prop_name;
  prop_name << "stored_contour_" << cur_num;
  this->properties[prop_name.str()] = new Property("");
  this->properties[prop_name.str()]->setText(true);
  this->properties[prop_name.str()]->set(oss.str());
}

static std::vector<cv::Point> deserializeContour(const std::string &str) {
  std::vector<cv::Point> contour;
  std::istringstream iss(str);
  std::string pair;
  while(std::getline(iss, pair, ';')) {
    size_t comma = pair.find(',');
    if(comma != std::string::npos) {
      int x = std::stoi(pair.substr(0, comma));
      int y = std::stoi(pair.substr(comma + 1));
      contour.push_back(cv::Point(x, y));
    }
  }
  return contour;
}

void HuObjectFinderModule::clearRecognizedObjects() {
  DataGenericList::iterator it;
  for(it = this->recognized_objects.begin(); it != this->recognized_objects.end(); it++) delete (*it);
  this->recognized_objects.clear();
}

inline float HuObjectFinderModule::boundingBoxCheck(const std::vector<cv::Point> &cont1, const std::vector<cv::Point> &cont2,
                                                    cv::RotatedRect &mar) {
  // The Hu moments are unaware of size. We want that, however, so that
  // we can distinguish differently sized objects of similar shape.
  cv::RotatedRect mar1 = cv::minAreaRect(cont1);
  mar = cv::minAreaRect(cont2);
  return fabs(mar1.size.width * mar1.size.height - mar.size.width * mar.size.height);
}

inline int countHolesInContour(const std::vector<cv::Vec4i> &hierarchy, int contour_idx) {
  // Count child contours (holes) using hierarchy
  // hierarchy[i] = [next, prev, child, parent]
  int count = 0;
  int child = hierarchy[contour_idx][2];
  while(child >= 0) {
    count++;
    child = hierarchy[child][0];  // next sibling
  }
  return count;
}

inline match HuObjectFinderModule::findMatchingShape(const std::vector<cv::Point> &cont, cv::RotatedRect &mar) {
  // Checks if cont matches any of the stored contours.
  // Returns index of the most similar contour, or -1 if none was found.
  int index = -1;
  int min_index = -1;
  int min_diff_index = -1;

  double matchscore = NAN, diff = NAN;
  double max_score = this->property("max_match_score").asDouble();
  double min_score = max_score;
  const double max_diff = this->property("max_size_difference").asDouble();
  double min_diff = max_diff;
  bool consider_shape = this->properties["consider_shape"]->asBool();
  bool possible = false;

  for(size_t si = 0; si < this->stored_contours.size(); si++) {
    index = si;

    if(this->stored_contours[si].empty()) continue;

    diff = this->boundingBoxCheck(this->stored_contours[si], cont, mar);
    // Check for all possible BB's, not only the smallest.
    if(diff <= max_diff) {
      // OK, at least the BB check succeeds.
      if(diff < min_diff) {
        // Memorize the object whose BB is most similar in case this is
        // all we consider.
        min_diff = diff;
        min_diff_index = index;
      }

      if(consider_shape) {
        matchscore = cv::matchShapes(this->stored_contours[si], cont, cv::CONTOURS_MATCH_I2, 0);
        if(matchscore < min_score)
          min_score = matchscore;
        else
          continue;
      }
      // If we reach this point, we can assume that we have at least a BB match.
      // So it's safe to set index.
      min_index = index;
    }
  }
  // If we have a BB match but no shape match (although considered), this blob
  // *might* be an object where detection just failed. Indicate that.
  possible = (min_diff_index >= 0) && (consider_shape && !(min_index >= 0));

  // If shape was not considered, don't just return the first matching BB's
  // index, but at least the index of the BB with the smallest difference.
  index = consider_shape ? min_index : min_diff_index;

  if(this->property("draw_bounding_box").asBool() && this->output->getObserverCount() && (possible || index >= 0)) {
    std::ostringstream idtext;
    int min_id = this->property("min_id").asInteger();
    int x = (int)mar.center.x;
    int y = (int)mar.center.y;
    int margin = 13;
    draw_box(*this->output_buffer, mar);
    idtext.str("");
    if(possible)
      idtext << "p";
    else
      idtext << "ID: " << min_index + min_id;
    cv::putText(*this->output_buffer, idtext.str(), cv::Point(x, y - margin), cv::FONT_HERSHEY_DUPLEX, 0.3, cv::Scalar(255), 1);

    idtext.str("");
    idtext << "MinDiff: " << min_diff << " / " << max_diff;
    cv::putText(*this->output_buffer, idtext.str(), cv::Point(x, y), cv::FONT_HERSHEY_DUPLEX, 0.3, cv::Scalar(255), 1);

    idtext.str("");
    idtext << "MinScore: " << min_score << " / " << max_score;
    cv::putText(*this->output_buffer, idtext.str(), cv::Point(x, y + margin), cv::FONT_HERSHEY_DUPLEX, 0.3, cv::Scalar(255), 1);
  }

  match m;
  m.first = index;
  m.second = possible;
  return m;
}

void HuObjectFinderModule::applyFilter(cv::Mat &image) {
  this->clearRecognizedObjects();

  // If this is the first time that applyFilter is called, restore contours from preset.
  if(!this->contours_restored) {
    int cur_id = this->properties["min_id"]->asInteger() + 1;
    std::ostringstream cur_prop_name;
    cur_prop_name << "stored_contour_" << cur_id;
    while(this->properties.count(cur_prop_name.str()) > 0) {
      Property *cur_prop = this->properties[cur_prop_name.str()];
      std::vector<cv::Point> cur_cont = deserializeContour(cur_prop->asString());
      this->stored_contours.push_back(cur_cont);

      cur_id++;
      cur_prop_name.str("");
      cur_prop_name << "stored_contour_" << cur_id;
    }
    this->contours_restored = true;
  }

  image.copyTo(*this->output_buffer);

  bool draw_mask = this->output_mask->getObserverCount() > 0;
  if(draw_mask) {
    if(this->mask == nullptr) this->mask = new cv::Mat(image.size(), image.type());
    this->mask->setTo(cv::Scalar(255));
  }

  std::vector<std::vector<cv::Point>> contours;
  std::vector<cv::Vec4i> hierarchy;
  double area = NAN;
  double min_area = this->property("min_area").asDouble();

  cv::Mat temp;
  this->output_buffer->copyTo(temp);
  cv::findContours(temp, contours, hierarchy, cv::RETR_CCOMP, cv::CHAIN_APPROX_SIMPLE);

  cv::Size size = image.size();
  DataGenericContainer *obj = nullptr;
  cv::RotatedRect mar;

  int matched_index = 0, min_id = 0;
  float w = static_cast<float>(size.width);
  float h = static_cast<float>(size.height);
  bool possible = false;
  match m;
  std::string implements;

  // Consider all the contours that are in the current frame...
  for(size_t ci = 0; ci < contours.size(); ci++) {
    cv::drawContours(*this->output_buffer, contours, (int)ci, cv::Scalar(255));
    area = cv::contourArea(contours[ci]);
    if(area > min_area) {
      m = this->findMatchingShape(contours[ci], mar);
      if(!this->stored_contours.empty() && this->stored_contours.back().empty()) {
        this->stored_contours.pop_back();
        if(m.first < 0) {
          this->stored_contours.push_back(contours[ci]);
          this->serializeContour(contours[ci]);
        }
        break;
      }

      min_id = this->property("min_id").asInteger();
      possible = m.second;
      if((m.first >= 0) || possible) {
        if(draw_mask) {
          draw_box(*this->mask, mar, true);
          this->output_mask->push(this->mask);
        }

        obj = new DataGenericContainer();
        obj->properties["type"] = new Property("blob");
        implements.clear();
        implements = "markerlessobject,pos,volatileangle";
        if(possible) { implements += ",volatile"; }
        obj->properties["implements"] = new Property(implements);
        obj->properties["x"] = new Property(mar.center.x / w);
        obj->properties["y"] = new Property(mar.center.y / h);

        // Radians, so 0..2PI!
        obj->properties["angle"] = new Property(Utils::degToRad(mar.angle));
        obj->properties["fiducial_id"] = new Property(possible ? -1 : min_id + m.first);
        this->recognized_objects.push_back(obj);
      }
    }
    // Skip to next top-level contour (skip holes)
    // In RETR_CCOMP, hierarchy[ci][0] is the next contour at same level
  }
  this->output_data->pushList(this->published, this->recognized_objects);
}

}  // namespace mantle
