/*
 * This module can be used to detect a hand in an image.
 * The output is binary image showing the hand's outline, the fingertips (as
 * white circles) and the center of the hand (white rectangle).
 * The following steps are performed:
 *		1. The contours of the segmented hand are found.
 *		   If the area of the contour is not above a certain threshold, the
 *		   contour can be discarded.
 *		2. The convex hull of the contour is determined and convexity defects
 *		   calculated. The defects that are more than a given threshold
 *		   away from the convex hull are considered. Their start and endpoint
 *		   is interpreted as fingertips.
 *		   Since there are 5 fingers visible at max, we consider only the
 *		   strongest defects, of which we only take 5 at a max. (1 def = 2 points)
 *		3. Since there could (should) be double-detections of the index, middle
 *		   and ring finger, we merge fingertips that are in very close proximity
 *		   of each other.
 */

#include <assert.h>
#include <math.h>
#include "FingerTipFinderModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(
    FingerTipFinder, "native",
    "Detects a hand in a binary image and finds its fingertips and palm center from the contour's convexity defects. Expects a 1-channel "
    "binary image of the segmented hand (e.g. from ColorRange); outputs a blob list with the palm center and up to five fingertips.");
MODULE_CLASSIFY(FingerTipFinder, "detection", "cpu", "hands");

struct FTPoint {
  int x;
  int y;

  FTPoint(int x, int y) {
    this->x = x;
    this->y = y;
  }
};

typedef std::pair<float, int> depthToIndex;  // depth + defect index
typedef std::pair<double, FTPoint> doubleToPoint;

template <class T>
bool sort_pred(T left, T right) {
  return left.first > right.first;
}

static bool _in2(std::vector<int> &vec, int e) {
  for(unsigned int i = 0; i < vec.size(); i++)
    if(vec[i] == e) return true;
  return false;
}

FingerTipFinderModule::FingerTipFinderModule() : ImageFilterModule() {
  MODULE_INIT();

  this->output_data = new DataStream("blob");
  this->declareOutput(1, &this->output_data, new DataStreamInfo("data", "blob", "List of blobs: palm center and fingertips, x, y (0..1)"));
  this->property("use_thread").set(true);  // ~40 ms a frame: keeps the GUI and windows responsive

  this->properties["min_distance"] = new Property(20., "Min convexity defect depth (px) for a finger gap");
  this->properties["min_area"] = new Property(150., "Min contour area (px) to be considered a hand");
  this->properties["merge_distance"] = new Property(25., "Fingertips closer than this (px) are merged");
  this->properties["merge_distance"]->setMin(0.0);
  this->properties["merge_distance"]->setMax(100.0);
  this->properties["adaptive_merge"] = new Property(true, "Automatically adjust merge_distance when not 5 fingers are found");

  this->setInputType(0, "cv::Mat");
  this->setOutputType(0, "cv::Mat");
}

FingerTipFinderModule::~FingerTipFinderModule() {
  this->clearFingertips();
  for(auto *item : this->published) delete item;
}

void FingerTipFinderModule::clearFingertips() {
  DataGenericList::iterator it;
  for(it = this->fingertips.begin(); it != this->fingertips.end(); it++) delete (*it);
  this->fingertips.clear();
}

void FingerTipFinderModule::applyFilter(cv::Mat &image) {
  std::vector<std::vector<cv::Point>> contours;
  std::vector<cv::Vec4i> hierarchy;

  this->clearFingertips();

  // First step, search contours
  cv::Mat temp;
  image.copyTo(temp);
  cv::findContours(temp, contours, hierarchy, cv::RETR_CCOMP, cv::CHAIN_APPROX_SIMPLE);
  if(this->output_buffer) this->output_buffer->setTo(cv::Scalar(0));

  // No contours found ? Just leave :)
  if(contours.empty()) goto send_and_exit;

  // Search palm center, if not found, leave.
  if(!this->searchPalmCenter(image, contours)) goto send_and_exit;

  // Search finger, if any problem, leave.
  if(!this->searchFingerTips(image, contours)) {
    this->clearFingertips();
    goto send_and_exit;
  }

send_and_exit:;
  // Publish this frame's list: readers lock the stream while they copy it, so
  // swap under that lock (the module can run on its own thread).
  this->output_data->lock();
  this->published.swap(this->fingertips);
  this->output_data->unlock();
  this->output_data->push(&this->published);
  this->clearFingertips();  // the previous frame's items
}

bool FingerTipFinderModule::searchPalmCenter(cv::Mat &source, const std::vector<std::vector<cv::Point>> &contours) {
  cv::Point botleft, topright;
  cv::Size size = source.size();
  bool found_center = false;
  double min = NAN, max = NAN, cur_val = NAN;
  double tolerance = 0.5;
  int peak_x = 0, peak_y = 0;
  unsigned int i = 0, j = 0;
  std::vector<doubleToPoint> peaks;
  std::vector<doubleToPoint> strong_peaks;
  DataGenericContainer *item = nullptr;

  // Draw contours
  cv::Mat filledhand = cv::Mat::zeros(size, CV_8UC1);
  cv::Mat dist;

  cv::drawContours(filledhand, contours, -1, cv::Scalar(255), cv::FILLED);
  cv::distanceTransform(filledhand, dist, cv::DIST_L2, cv::DIST_MASK_PRECISE);

  cv::Mat scaled;
  dist.convertTo(scaled, CV_8UC1, 5.0, 0);
  scaled.copyTo(*this->output_buffer);

  // Find all the peaks in the image that have their value
  // between min_dist_value and max_dist_value
  int rows = this->output_buffer->rows;
  int cols = this->output_buffer->cols;
  min = 0.0;
  max = 500.;

  for(i = 0; i < (unsigned int)cols; i++) {
    for(j = 0; j < (unsigned int)rows; j++) {
      cur_val = this->output_buffer->at<uchar>(j, i);
      if((min < cur_val) && (cur_val < max)) peaks.push_back(doubleToPoint(cur_val, FTPoint(i, j)));
    }
  }

  // No center found ? Stop the processing.
  if(peaks.empty()) return false;

  // We're only interested in the strongest peak. Discard the rest.
  std::sort(peaks.begin(), peaks.end(), sort_pred<doubleToPoint>);

  found_center = true;

  // Likely we have many strong peaks with a very similar value in
  // close proximity to each other. In that case, take the mean
  // of their position.
  int xsum = 0, ysum = 0;
  for(i = 0; i < peaks.size(); i++)
    if(peaks[0].first - peaks[i].first < tolerance) strong_peaks.push_back(peaks[i]);

  for(i = 0; i < strong_peaks.size(); i++) {
    xsum += strong_peaks[i].second.x;
    ysum += strong_peaks[i].second.y;
  }

  peak_x = xsum / strong_peaks.size();
  peak_y = ysum / strong_peaks.size();

  // Draw the contour, fingertips and palm center
  if(this->output->getObserverCount() > 0) {
    this->output_buffer->setTo(cv::Scalar(0));
    cv::drawContours(*this->output_buffer, contours, -1, cv::Scalar(255));
    unsigned int radius = 5;
    if(found_center) {
      botleft = cv::Point(peak_x - (int)radius, peak_y - (int)radius);
      topright = cv::Point(peak_x + (int)radius, peak_y + (int)radius);
      cv::rectangle(*this->output_buffer, botleft, topright, cv::Scalar(255));
    }
  }

  // Push the center (center will be always 0)
  item = new DataGenericContainer();
  item->properties["type"] = new Property("blob");
  item->properties["implements"] = new Property("handcenter,pos,node");
  item->properties["x"] = new Property(peak_x / static_cast<float>(size.width));
  item->properties["y"] = new Property(peak_y / static_cast<float>(size.height));
  item->properties["node_id"] = new Property(0);
  this->fingertips.push_back(item);

  return true;
}

bool FingerTipFinderModule::searchFingerTips(cv::Mat &source, const std::vector<std::vector<cv::Point>> &contours) {
  cv::Size size = source.size();
  double area = NAN, max_area = 0;
  double min_dist = NAN, distance = NAN, merge_distance = NAN;
  float depth = NAN;
  std::vector<cv::Point> points;
  std::vector<depthToIndex> def_depths;
  std::vector<double> distances;
  std::vector<int> suppressed;
  unsigned int i = 0, j = 0, radius = 0;
  DataGenericContainer *item = nullptr;

  // Find the exterior contour (i.e. the hand has to be white) that has the greatest area
  int max_cont_idx = 0;
  for(size_t ci = 0; ci < contours.size(); ci++) {
    area = cv::contourArea(contours[ci]);
    area *= area;
    if(area >= max_area) {
      max_area = area;
      max_cont_idx = ci;
    }
  }

  // Ignore contours whose area is too small, they're likely not hands anyway
  if(max_area < this->property("min_area").asDouble()) return false;

  const std::vector<cv::Point> &contour = contours[max_cont_idx];

  // Compute the convex hull of the contour (returns indices)
  std::vector<int> hull_indices;
  cv::convexHull(contour, hull_indices, true, false);

  // Compute the convexity defects of the convex contour with respect to the convex hull.
  // The fingertips are at the start and endpoints of the defects
  std::vector<cv::Vec4i> defects;
  if(hull_indices.size() > 2 && contour.size() > 2) cv::convexityDefects(contour, hull_indices, defects);

  // Sort the defects based on their distance from the convex hull
  // Vec4i: [start_index, end_index, farthest_pt_index, fixpt_depth]
  for(i = 0; i < defects.size(); i++) {
    float d = defects[i][3] / 256.0f;  // fixpt_depth is in fixed-point (8.8)
    def_depths.push_back(depthToIndex(d, i));
  }
  std::sort(def_depths.begin(), def_depths.end(), sort_pred<depthToIndex>);

  // Find the start and end points of the 4 best defects
  for(i = 0; i < def_depths.size(); i++) {
    // 5 Fingers max, i.e. 4 defects max.
    if(i == 4) break;
    depth = def_depths[i].first;
    min_dist = this->property("min_distance").asDouble();
    if(min_dist > depth) continue;
    int defect_idx = def_depths[i].second;
    points.push_back(contour[defects[defect_idx][0]]);  // start point
    points.push_back(contour[defects[defect_idx][1]]);  // end point
  }

  // Merge almost coinciding points
  merge_distance = this->property("merge_distance").asDouble();
  for(i = 0; i < points.size(); i++) {
    cv::Point &p1 = points[i];
    for(j = i + 1; j < points.size(); j++) {
      if(_in2(suppressed, j)) continue;
      cv::Point &p2 = points[j];
      distance = sqrt(pow((double)(p1.x - p2.x), 2.0) + pow((double)(p1.y - p2.y), 2.0));
      distances.push_back(distance);
      if(distance <= merge_distance) suppressed.push_back(j);
    }
  }

  // If there were more or less than 5 fingers detected, we should adapt the merge distance
  // Heuristic: If the hand was somewhat spread out, there were >= 18 distances computed
  if(this->property("adaptive_merge").asBool() && 18 <= distances.size() && (points.size() - suppressed.size()) != 5) {
    std::sort(distances.begin(), distances.end());

    // Now we want to set the merge_distance to a bit more than the
    // largest of the three smallest distances.
    this->property("merge_distance").set(distances[2] + 1.);
  }

  // Draw fingers
  if(this->output->getObserverCount() > 0) {
    radius = 10;
    for(i = 0; i < points.size(); i++) {
      if(_in2(suppressed, i)) continue;
      cv::circle(*this->output_buffer, points[i], radius, cv::Scalar(255), -1);
    }
  }

  // Push fingers
  for(i = 0; i < points.size(); i++) {
    if(_in2(suppressed, i)) continue;

    cv::Point &p = points[i];
    item = new DataGenericContainer();
    item->properties["type"] = new Property("blob");
    item->properties["implements"] = new Property("fingertip,pos,node");
    item->properties["x"] = new Property(p.x / static_cast<float>(size.width));
    item->properties["y"] = new Property(p.y / static_cast<float>(size.height));
    item->properties["node_id"] = new Property(static_cast<int>(i + 1));
    item->properties["parent_node_id"] = new Property(0);
    this->fingertips.push_back(item);
  }

  return true;
}

}  // namespace mantle
