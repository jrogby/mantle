#include <assert.h>
#include "sstream"
#include "BlobCalibrationModule.h"
#include "../Log.h"
#include <stdio.h>

namespace mantle {

MODULE_DECLARE(BlobCalibration, "native",
               "Maps tracked blob positions from camera coordinates to screen coordinates using a grid of calibration points and "
               "triangulation. Set 'calibrate' to true and touch each shown point in turn; afterwards incoming 'trackedblob' positions are "
               "transformed. Place it after a blob tracker and before Tuio.");
MODULE_CLASSIFY(BlobCalibration, "utility", "cpu", "blobs");

// callback used for rows and cols. if these properties is updated,
// refresh the GUI.
void mocalibrationmodule_update_size(Property *property, void *userdata) {
  BlobCalibrationModule *module = static_cast<BlobCalibrationModule *>(userdata);
  assert(userdata != nullptr);
  module->buildScreenPoints();
}

void mocalibrationmodule_activate_calibration(Property *property, void *userdata) {
  BlobCalibrationModule *module = static_cast<BlobCalibrationModule *>(userdata);
  assert(userdata != nullptr);
  LOG(MANTLE_DEBUG, "Setting calibration prperty" << property->asBool() << "was: " << module->property("calibrate").asBool());
  if(property->asBool()) module->resetCalibration();
}

void mocalibrationmodule_surfacepoints_changed(Property *property, void *userdata) {
  BlobCalibrationModule *module = static_cast<BlobCalibrationModule *>(userdata);
  assert(userdata != nullptr);
  PointList screenPoints = module->property("screenPoints").asPointList();
  PointList surfacePoints = module->property("surfacePoints").asPointList();
  if(screenPoints.size() == surfacePoints.size()) {
    module->notifyTriangulate();
    // The surfacepoints might have been filled in by starting from a preset.
    module->calibrated = true;
  }
}

BlobCalibrationModule::BlobCalibrationModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT | MANTLE_MODULE_GUI) {
  MODULE_INIT();

  // declare input/output

  this->input = nullptr;
  this->output = new DataStream("trackedblob");
  this->declareInput(0, &this->input, new DataStreamInfo("data", "trackedblob", "Tracked blobs in camera coordinates (x, y 0..1)"));
  this->declareOutput(0, &this->output,
                      new DataStreamInfo("data", "trackedblob", "Tracked blobs in calibrated screen coordinates (x, y 0..1)"));

  this->properties["rows"] = new Property(3, "Number of calibration point rows (min 2)");
  this->properties["rows"]->setMin(2);
  this->properties["rows"]->addCallback(mocalibrationmodule_update_size, this);
  this->properties["cols"] = new Property(3, "Number of calibration point columns (min 2)");
  this->properties["cols"]->setMin(2);
  this->properties["cols"]->addCallback(mocalibrationmodule_update_size, this);
  this->properties["screenPoints"] = new Property(PointList(), "Calibration target points in screen space (0..1, generated)");
  this->properties["surfacePoints"] = new Property(PointList(), "Measured touch positions for each screen point");
  this->properties["surfacePoints"]->addCallback(mocalibrationmodule_surfacepoints_changed, this);
  this->properties["calibrate"] = new Property(false, "Start calibration: touch each displayed point in turn");
  this->properties["calibrate"]->addCallback(mocalibrationmodule_activate_calibration, this);
  // Minimum frames that the user has to press a calibration point
  this->properties["duration_per_point"] = new Property(50, "Frames a point must be touched before moving to the next");
  this->properties["duration_per_point"]->addCallback(mocalibrationmodule_activate_calibration, this);

  this->retriangulate = false;
  this->rect = cv::Rect(0, 0, 5000, 5000);
  this->active_point = 0;
  this->last_id = -1;
  this->last_finished_id = -1;
  this->current_duration = 0;
  this->current_touch = nullptr;
  this->calibrated = false;

  this->subdiv = nullptr;

  this->buildScreenPoints();
}

void BlobCalibrationModule::resetCalibration() {
  this->last_id = -1;
  this->active_point = 0;
}

void BlobCalibrationModule::buildScreenPoints() {
  // TODO handle saving of additionnal point in another list than screenPoints
  int mx = this->property("cols").asInteger();
  int my = this->property("rows").asInteger();
  float dx = 1.0 / ((float)mx - 1);
  float dy = 1.0 / ((float)my - 1);
  std::ostringstream oss;
  oss.str("");
  for(int x = 0; x < mx; x++) {
    for(int y = 0; y < my; y++) {
      oss << (x * dx) << ",";
      oss << (y * dy) << ";";
    }
  }

  this->property("screenPoints").set(oss.str());
  this->notifyGui();
}

BlobCalibrationModule::~BlobCalibrationModule() {
  for(auto *item : this->blobs) delete item;
  for(auto *item : this->next) delete item;
  delete this->subdiv;
  this->subdiv = nullptr;
}

void BlobCalibrationModule::guiFeedback(const std::string &type, double x, double y) { this->notifyGui(); }

void BlobCalibrationModule::guiBuild() {
  std::ostringstream oss;
  PointList screenPoints = this->property("screenPoints").asPointList();
  PointList::iterator it;
  unsigned int index = 0;

  this->gui.clear();
  this->gui.push_back("viewport 1000 1000");
  this->gui.push_back("color 0 121 184");

  for(it = screenPoints.begin(); it != screenPoints.end(); it++) {
    if(index == this->active_point) this->gui.push_back("color 255 255 255");

    oss.str("");
    oss << "circle " << (int)(it->x * 1000.) << " " << (int)(it->y * 1000.) << " 50";
    this->gui.push_back(oss.str());

    if(index == this->active_point) this->gui.push_back("color 120 120 120");

    index++;
  }

  // draw delaunay triangles ?
  if(this->subdiv == nullptr) return;

  this->gui.push_back("color 255 255 255");

  std::vector<cv::Vec6f> triangleList;
  this->subdiv->getTriangleList(triangleList);

  for(size_t i = 0; i < triangleList.size(); i++) {
    cv::Vec6f t = triangleList[i];
    cv::Point2f pts[3] = {cv::Point2f(t[0], t[1]), cv::Point2f(t[2], t[3]), cv::Point2f(t[4], t[5])};

    // Draw edges of triangle, but only if both vertices map to screen points
    for(int j = 0; j < 3; j++) {
      int next = (j + 1) % 3;
      int vid1 = this->subdiv->findNearest(pts[j]);
      int vid2 = this->subdiv->findNearest(pts[next]);
      if(vid1 >= 0 && vid2 >= 0 && this->delaunayToScreen.find(vid1) != this->delaunayToScreen.end() &&
         this->delaunayToScreen.find(vid2) != this->delaunayToScreen.end()) {
        Point org = this->delaunayToScreen[vid1];
        Point dst = this->delaunayToScreen[vid2];

        oss.str("");
        oss << "line " << int(org.x * 1000.);
        oss << " " << int(org.y * 1000.);
        oss << " " << int(dst.x * 1000.);
        oss << " " << int(dst.y * 1000.);
        this->gui.push_back(oss.str());
      }
    }
  }

  // draw the calibrated touches
  if(this->input != nullptr) {
    DataGenericList::iterator it;
    int x = 0, y = 0;
    this->output->lock();  // this->blobs is what the output points to
    for(it = this->blobs.begin(); it != this->blobs.end(); it++) {
      x = (int)((*it)->properties["x"]->asDouble() * 1000.);
      y = (int)((*it)->properties["y"]->asDouble() * 1000.);

      this->gui.push_back("color 121 0 184");

      oss.str("");
      oss << "circle " << x << " " << y << " 80";
      this->gui.push_back(oss.str());

      this->gui.push_back("color 255 255 255");

      oss.str("");
      oss << "line " << x - 160 << " " << y << " " << x + 160 << " " << y;
      this->gui.push_back(oss.str());

      oss.str("");
      oss << "line " << x << " " << y - 160 << " " << x << " " << y + 160;
      this->gui.push_back(oss.str());
    }
    this->output->unlock();
  }
}

void BlobCalibrationModule::triangulate() {
  // We first triangulate all the surfacePoints.
  // Afterwards, in transform mode when a new touch occurrs, we can
  // simply look up the triangle in which the touch was performed
  // and get the barycentric parameters of the touch in that triangle.
  // We then use these to compute the on screen coordinate of the touch.
  PointList screenPoints = this->property("screenPoints").asPointList();
  PointList surfacePoints = this->property("surfacePoints").asPointList();
  assert(screenPoints.size() == surfacePoints.size());

  this->delaunayToScreen.clear();
  delete this->subdiv;
  this->subdiv = new cv::Subdiv2D(this->rect);

  //add all the surfacepoints we collected to the subdivision
  //use the delaunayToScreen map to associate them with corresponding screen point
  PointList::iterator it, its;
  for(it = surfacePoints.begin(), its = screenPoints.begin(); it != surfacePoints.end(); it++, its++) {
    cv::Point2f fp(it->x, it->y);
    int vid = this->subdiv->insert(fp);
    this->delaunayToScreen[vid] = (*its);
  }

  this->retriangulate = false;
  this->notifyGui();
}

void BlobCalibrationModule::calibrate() {
  DataGenericList *blobs = static_cast<DataGenericList *>(input->getData());
  DataGenericContainer *touch = nullptr;
  PointList screenPoints;
  Point surfacePoint, p;

  // We only calibrate the current point if there is an unambiguous amount of touches
  if(blobs->size() != 1) return;

  // We now want to assign each point its coordinates on the touch surface
  touch = (*blobs)[0];

  // We're starting calibration again, so discard all old calibration results
  if(this->active_point == 0) this->property("surfacePoints").set("");

  // screenPoints and corresponding surfacePoint have the same index in their respective vector
  PointList surfacePoints = this->property("surfacePoints").asPointList();
  surfacePoint.x = touch->properties["x"]->asDouble();
  surfacePoint.y = touch->properties["y"]->asDouble();

  unsigned int blob_id = touch->properties["blob_id"]->asInteger();
  if(blob_id == this->last_id) {
    // This means we have seen this touch before in the previous frame.
    // TODO refine
    // Don't reuse it to calibrate the next point, but refine the surfacePoints
    // position by taking the mean. Useful for e.g. laser tracking where you don't
    // hit the calibration point right immediately.
    //unsigned int last_index = surfacePoints.size()-1;
    if(this->last_finished_id == blob_id) { return; }
    if(this->current_touch == nullptr) {
      this->current_touch = &(surfacePoint);
      assert(this->current_duration == 0);
    }
    this->current_touch->x = (this->current_touch->x + surfacePoint.x) / 2.;
    this->current_touch->y = (this->current_touch->y + surfacePoint.y) / 2.;
    this->current_duration++;
  } else {
    // The calibration touch was interrupted. Start new calibration attempt for that touch.
    this->current_touch = nullptr;
    this->current_duration = 0;
    this->last_id = -1;
  }

  this->last_id = touch->properties["blob_id"]->asInteger();

  if(this->current_duration < this->property("duration_per_point").asInteger()) { return; }

  // OK, this point was calibrated long enough
  // Indicate that this blob id is finished and shouldn't be used to calibrate anymore
  this->last_finished_id = this->last_id;
  assert(last_id == blob_id);
  surfacePoints.push_back(*(this->current_touch));
  this->current_touch = nullptr;
  this->current_duration = 0;
  this->property("surfacePoints").set(surfacePoints);

  LOG(MANTLE_DEBUG, "calibrarting   # of screenPoints: " << screenPoints.size() << "# of surfacePoints: " << surfacePoints.size());
  LOG(MANTLE_DEBUG, "Processing point #" << this->active_point);

  // TODO While calibrating, this list MUST NOT change!
  screenPoints = this->property("screenPoints").asPointList();
  if(this->active_point == screenPoints.size() - 1) {
    // We have calibrated all points, so we're done.
    LOG(MANTLE_DEBUG, "Calibration complete!");
    this->active_point = 0;
    this->property("calibrate").set(false);
    this->calibrated = true;
    this->triangulate();
    return;
  }

  LOG(MANTLE_DEBUG, "# of screenPoints: " << screenPoints.size());
  LOG(MANTLE_DEBUG, "Processing point #" << this->active_point);

  p = screenPoints[this->active_point];
  LOG(MANTLE_DEBUG, "(" << p.x << ", " << p.y << ") is mapped to (" << surfacePoint.x << ", " << surfacePoint.y << ").");

  // Proceed with the next grid point
  this->active_point++;

  // Inform gui to update
  this->notifyGui();
}

void BlobCalibrationModule::transformPoints() {
  // Calibration & triangulation is done. Just convert the point coordinates.
  DataGenericList *blobs = static_cast<DataGenericList *>(input->getData());
  DataGenericList::iterator it;

  for(auto *item : this->next) delete item;
  this->next.clear();
  for(it = blobs->begin(); it != blobs->end(); it++) {
    // Get the camera/surface coordinates of the blob
    double blob_x = (*it)->properties["x"]->asDouble();
    double blob_y = (*it)->properties["y"]->asDouble();

    // Find the closest edge the point falls onto or right to
    int edge = 0;
    int vertex = 0;
    cv::Point2f P(blob_x, blob_y);
    int loc = this->subdiv->locate(P, edge, vertex);
    if(loc == cv::Subdiv2D::PTLOC_VERTEX) {
      Point screen_point = this->delaunayToScreen[vertex];
      DataGenericContainer *blob = new DataGenericContainer();
      blob->properties["type"] = new Property("trackedblob");
      blob->properties["blob_id"] = new Property((*it)->properties["blob_id"]->asInteger());
      blob->properties["implements"] = new Property((*it)->properties["implements"]->asString());
      // FIXME copy all the properties, not just x/y
      blob->properties["x"] = new Property(screen_point.x);
      blob->properties["y"] = new Property(screen_point.y);
      this->next.push_back(blob);
      continue;
    }
    // P is inside the triangle, so we must compute barycentric coords for P with
    // respect to the triangle. To find the triangle, we traverse the edges
    // around the right facet, to get the vertices that make up the triangle containing P.
    //
    // A, B, C are given in surface coordinates!
    int orgV = 0, dstV = 0;
    this->subdiv->edgeOrg(edge, nullptr);
    int eA = edge;
    orgV = this->subdiv->edgeOrg(eA);
    int eB = this->subdiv->getEdge(eA, cv::Subdiv2D::NEXT_AROUND_RIGHT);
    int vidB = this->subdiv->edgeOrg(eB);
    int eC = this->subdiv->getEdge(eB, cv::Subdiv2D::NEXT_AROUND_RIGHT);
    int vidC = this->subdiv->edgeOrg(eC);
    cv::Point2f a = this->subdiv->getVertex(orgV), b = this->subdiv->getVertex(vidB), c = this->subdiv->getVertex(vidC);

    // XXX Should this computation turn out to be too costly for each blob in each frame,
    //	   it can be speeded up by computing a map of surface2screen points for each pixel
    //	   of the camera image and then just looking the appropriate coordinates up from the map!
    //
    // This is one way to compute the barycentric coordinates. Other attempts use
    // matrices and determinants or stuff like that. This approach suffices here.
    float entire_area = (a.x - b.x) * (a.y - c.y) - (a.y - b.y) * (a.x - c.x);
    float area_a = (blob_x - b.x) * (blob_y - c.y) - (blob_y - b.y) * (blob_x - c.x);
    float area_b = (a.x - blob_x) * (a.y - c.y) - (a.y - blob_y) * (a.x - c.x);

    // Compute the barycentric coords alpha, beta, gamma based on the area.
    float alpha = area_a / entire_area;
    float beta = area_b / entire_area;
    // Set alpha + beta + gamma == 1 (True if point inside triangle,
    // with alpha, beta and gamma each between 0 and 1)
    float gamma = 1.0f - alpha - beta;

    Point A_screen = this->delaunayToScreen[orgV];
    Point B_screen = this->delaunayToScreen[vidB];
    Point C_screen = this->delaunayToScreen[vidC];

    // Transform the point into screen space by interpolating the three vertices
    // of the enclosing triangle in screen space with the barycentric coordinates.
    Point P_transformed;
    P_transformed.x = alpha * A_screen.x + beta * B_screen.x + gamma * C_screen.x;
    P_transformed.y = alpha * A_screen.y + beta * B_screen.y + gamma * C_screen.y;

    // This must copy ALL blob attributes, even unknown ones (from different detectors)
    // Only adjust type, pos.
    // XXX Do we need to adjust w/h too?
    DataGenericContainer *blob = (*it)->clone();
    blob->properties["type"] = new Property("trackedblob");
    blob->properties["x"] = new Property(P_transformed.x);
    blob->properties["y"] = new Property(P_transformed.y);
    this->next.push_back(blob);

    LOG(MANTLE_DEBUG, "transformed Point |" << " in: " << P.x << "," << P.y << " out: " << P_transformed.x << "," << P_transformed.y);
  }

  this->output->pushList(this->blobs, this->next);
  this->notifyGui();
}

void BlobCalibrationModule::notifyTriangulate() { this->retriangulate = true; }

void BlobCalibrationModule::update() {
  bool calibrate = this->property("calibrate").asBool();

  assert(this->input != nullptr);

  this->input->lock();

  if(calibrate) {
    this->calibrate();
  } else {
    if(this->calibrated) {
      if(this->retriangulate) this->triangulate();
      this->transformPoints();
    }
  }
  this->input->unlock();
}

void BlobCalibrationModule::notifyData(DataStream *input) {
  assert(input != nullptr);
  assert(input == this->input);
  this->notifyUpdate();
}

void BlobCalibrationModule::start() { Module::start(); }

void BlobCalibrationModule::stop() { Module::stop(); }

}  // namespace mantle
