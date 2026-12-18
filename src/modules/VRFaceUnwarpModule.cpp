/*
 * VRFaceUnwarp: for each face in a VR frame, render a straight perspective
 * view (a virtual camera pointed at the face, rolled so the face is upright)
 * into a square cell of one atlas image: left eye in the left column, right
 * eye in the right column, one row per face. The existing face modules
 * (FaceDetector, FaceMask, FaceSwap, FaceRestore) then work on the atlas as on
 * any 2D image, and VRFaceRewarp puts the result back into the frame.
 *
 * Runs on the GPU from the decoded frame (Video 'frame', no copy). The lens
 * (layout, projection, FOV, fisheye circle) is detected from the video when
 * lens = auto (vr/Probe), or set by hand.
 *
 * Inputs : 0 frame (Frame, full resolution), 1 faces (FaceDetector on the VR frame)
 * Outputs: 0 atlas (BGR), 1 faces (in atlas coordinates), 2 crops (for
 *          VRFaceRewarp), 3 preview (frame with lens grid and crops; when connected)
 */

#include <algorithm>
#include <cmath>
#include <sstream>
#include "VRFaceUnwarpModule.h"
#include "../DataStream.h"
#include "../Log.h"
#include "../vr/VrGpu.h"

namespace mantle {

MODULE_DECLARE(VRFaceUnwarp, "native",
               "VR video: renders a straight, upright view of each face (both eyes) into one atlas image, so FaceMask, FaceSwap and "
               "FaceRestore work on VR footage; VRFaceRewarp puts the result back. Detects the lens (side by side / top-bottom, "
               "equirect / fisheye, FOV) by itself. Runs on the GPU from Video's 'frame' output.");
MODULE_CLASSIFY(VRFaceUnwarp, "face-fx", "gpu", "vr, face-swap");

static const double kDeg = M_PI / 180.0;

static void lens_edited(Property *, void *inst) { static_cast<VRFaceUnwarpModule *>(inst)->lensEdited(); }

VRFaceUnwarpModule::VRFaceUnwarpModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();
  this->in_frame = this->in_faces = nullptr;
  this->out_atlas = new DataStream("cv::Mat");
  this->out_faces = new DataStream("face");
  this->out_crops = new DataStream("VRCrops");
  this->out_preview = new DataStream("cv::Mat");
  this->frames.max_items = 6;  // decoded frames are GPU buffers from a pool: keep few
  this->declareInput(0, &this->in_frame, new DataStreamInfo("frame", "Frame", "Full-resolution VR frames (Video 'frame')"));
  this->declareInput(1, &this->in_faces, new DataStreamInfo("faces", "face", "Faces found on the VR frame (FaceDetector 'faces')"));
  this->declareOutput(0, &this->out_atlas,
                      new DataStreamInfo("atlas", "cv::Mat",
                                         "Face views: one square cell per face and eye (left eye left). Process it "
                                         "like a 2D image, then feed it to VRFaceRewarp"));
  this->declareOutput(1, &this->out_faces,
                      new DataStreamInfo("faces", "face", "The faces in atlas coordinates (landmarks mapped from the input faces)"));
  this->declareOutput(2, &this->out_crops,
                      new DataStreamInfo("crops", "VRCrops", "Crop geometry and source frame: connect to VRFaceRewarp"));
  this->declareOutput(3, &this->out_preview,
                      new DataStreamInfo("preview", "cv::Mat",
                                         "The frame with the lens grid, the image circle and the face crops drawn "
                                         "(made only when connected)"));

  // lens
  this->properties["lens"] = new Property("auto",
                                          "auto: detect layout, projection and FOV from the video (again when the frame size changes); "
                                          "manual: use the values below. Editing a value below switches to manual");
  this->properties["lens"]->setChoices("auto;manual");
  this->properties["detected"] = new Property("", "What the lens detection found");
  this->properties["detected"]->setReadOnly(true);
  this->properties["detect_again"] = new Property(false, "Run the lens detection again on the next frames");
  this->properties["layout"] = new Property("sbs",
                                            "How the eyes are stored: sbs = side by side (left eye left), sbs_rl = side by side "
                                            "with the left eye on the right (e.g. Canon dual fisheye), tb = top-bottom, mono");
  this->properties["layout"]->setChoices("sbs;sbs_rl;tb;mono");
  this->properties["projection"] =
      new Property("equirect", "Projection of each eye: equirect (VR180/VR360), fisheye (equidistant), fisheye_equisolid, flat (2D)");
  this->properties["projection"]->setChoices("equirect;fisheye;fisheye_equisolid;flat");
  this->properties["fov"] = new Property(180.0, "Horizontal field of view of one eye (degrees). Fisheye: across the image circle");
  this->properties["fov"]->setMin(10);
  this->properties["fov"]->setMax(360);
  this->properties["vfov"] = new Property(180.0, "Vertical field of view (degrees). Equirect: usually 180. Flat: 0 = from the aspect");
  this->properties["vfov"]->setMin(0);
  this->properties["vfov"]->setMax(180);
  this->properties["circle_x"] = new Property(0.5, "Fisheye image circle: centre, fraction of the eye width");
  this->properties["circle_y"] = new Property(0.5, "Fisheye image circle: centre, fraction of the eye height");
  this->properties["circle_rx"] = new Property(0.5, "Fisheye image circle: horizontal radius, fraction of the eye width");
  this->properties["circle_ry"] =
      new Property(0.0,
                   "Fisheye image circle: vertical radius, fraction of the eye height (0 = round). An oval circle comes from "
                   "footage scaled to another aspect");
  for(const char *k : {"layout", "projection", "fov", "vfov", "circle_x", "circle_y", "circle_rx", "circle_ry"})
    this->properties[k]->addCallback(lens_edited, this);
  // back to auto: the values may have been edited, detect them again
  this->properties["lens"]->addCallback(
      [](Property *p, void *self) {
        if(!Module::loading && p->asString() == "auto") static_cast<VRFaceUnwarpModule *>(self)->property("detect_again").set(true);
      },
      this);

  // crops
  this->properties["max_faces"] = new Property(1, "Faces per eye (largest first). One person seen by both eyes = 1");
  this->properties["max_faces"]->setMin(1);
  this->properties["max_faces"]->setMax(4);
  this->properties["crop_scale"] =
      new Property(2.4,
                   "Width of the view around a face, as a multiple of the face width (room for hair, chin and the crop "
                   "templates of the face models)");
  this->properties["crop_scale"]->setMin(1);
  this->properties["crop_scale"]->setMax(5);
  this->properties["cell_size"] = new Property("auto",
                                               "Pixels per face view. auto: the source's own resolution at the face (+25%), between 256 "
                                               "and max_cell. Bigger costs more in every face module");
  this->properties["cell_size"]->setChoices("auto;256;384;512;768;1024");
  this->properties["max_cell"] = new Property(768, "Largest automatic cell size (px)");
  this->properties["max_cell"]->setMin(256);
  this->properties["max_cell"]->setMax(2048);
  this->properties["upright"] = new Property(true, "Roll each view so the eyes are level (the face models expect upright faces)");
  this->properties["smoothing"] =
      new Property(0.6, "Steadies the views: 0 = follow the detector exactly, 0.9 = very steady (large moves are followed at once)");
  this->properties["smoothing"]->setMin(0);
  this->properties["smoothing"]->setMax(1);
  this->properties["stereo_link"] = new Property(true, "Both eyes of a face get the same view size and roll (consistent left/right)");

  this->setPropertyGroup("Lens", {"lens", "detected", "detect_again", "layout", "projection", "fov", "vfov", "circle_x", "circle_y",
                                  "circle_rx", "circle_ry"});
  this->setPropertyGroup("Face views", {"max_faces", "crop_scale", "cell_size", "max_cell", "upright", "smoothing", "stereo_link"});
  this->setPropertyShowIf("projection~fisheye", {"circle_x", "circle_y", "circle_rx", "circle_ry"});
  this->setPropertyShowIf("cell_size=auto", {"max_cell"});
}

VRFaceUnwarpModule::~VRFaceUnwarpModule() {
  if(this->probe_thread.joinable()) this->probe_thread.join();
  this->clearFaces();
  delete this->out_atlas;
  delete this->out_faces;
  delete this->out_crops;
  delete this->out_preview;
}

void VRFaceUnwarpModule::stop() {
  Module::stop();
  std::lock_guard<std::mutex> lk(this->mtx);
  this->frames.clear();
  this->tracks.clear();
}

void VRFaceUnwarpModule::clearFaces() {
  for(DataGenericContainer *c : this->faces) delete c;
  this->faces.clear();
}

void VRFaceUnwarpModule::lensEdited() {
  if(this->applying || Module::loading) return;
  if(this->property("lens").asString() == "auto") this->property("lens").set(std::string("manual"));
}

void VRFaceUnwarpModule::notifyData(DataStream *source) {
  if(source == this->in_frame) {
    FramePtr f;
    source->lock();
    if(source->getData() != nullptr) f = *static_cast<FramePtr *>(source->getData());
    long seq = source->getSeq();
    source->unlock();
    if(!f) return;
    {
      std::lock_guard<std::mutex> lk(this->mtx);
      this->frames.add(seq, f);
    }
    if(this->in_faces == nullptr) this->notifyUpdate();  // no faces: still detect the lens and show the preview
    return;
  }
  // faces: copy them now, in the producer's thread (it frees the list when it
  // makes the next one), then crop the frame they belong to
  std::vector<Det> dets;
  long seq = 0;
  this->readFaces(dets, 1, 1, seq);  // normalized; scaled to the frame in update()
  {
    std::lock_guard<std::mutex> lk(this->mtx);
    this->pending_faces = dets;
    this->pending_seq = seq;
    this->have_faces = true;
  }
  this->notifyUpdate();
}

vr::Lens VRFaceUnwarpModule::lensFromProperties() {
  vr::Lens l;
  l.proj = vr::projFromString(this->property("projection").asString());
  l.hfov = this->property("fov").asDouble();
  l.vfov = this->property("vfov").asDouble();
  l.cx = this->property("circle_x").asDouble();
  l.cy = this->property("circle_y").asDouble();
  l.rx = std::max(0.01, this->property("circle_rx").asDouble());
  l.ry = this->property("circle_ry").asDouble();
  return l;
}

void VRFaceUnwarpModule::readFaces(std::vector<Det> &out, double W, double H, long &seq) {
  out.clear();
  DataStream *in = this->in_faces;
  if(in == nullptr) return;
  in->lock();
  seq = in->getSeq();
  DataGenericList *list = static_cast<DataGenericList *>(in->getData());
  if(list) {
    for(DataGenericContainer *c : *list) {
      if(!c->hasProperty("face_x") || !c->hasProperty("width")) continue;
      auto num = [&](const char *k) { return c->properties[k]->asDouble(); };
      Det d;
      d.id = c->hasProperty("id") ? c->properties["id"]->asInteger() : 0;
      d.score = c->hasProperty("score") ? num("score") : 1;
      d.box = cv::Rect2f((float)(num("face_x") * W), (float)(num("face_y") * H), (float)(num("width") * W), (float)(num("height") * H));
      static const char *names[5][2] = {{"left_eye_x", "left_eye_y"},
                                        {"right_eye_x", "right_eye_y"},
                                        {"nose_x", "nose_y"},
                                        {"mouth_left_x", "mouth_left_y"},
                                        {"mouth_right_x", "mouth_right_y"}};
      d.has_lm = true;
      for(int j = 0; j < 5; j++) {
        if(!c->hasProperty(names[j][0]) || !c->hasProperty(names[j][1])) {
          d.has_lm = false;
          break;
        }
        d.lm[j] = cv::Point2f((float)(num(names[j][0]) * W), (float)(num(names[j][1]) * H));
      }
      out.push_back(d);
    }
  }
  in->unlock();
}

static double angleBetween(const cv::Vec3d &a, const cv::Vec3d &b) {
  return std::acos(std::max(-1.0, std::min(1.0, cv::normalize(a).dot(cv::normalize(b)))));
}

void VRFaceUnwarpModule::buildCrops(vr::CropSet &s, const std::vector<Det> &dets) {
  struct Cand {
    int eye, rank;
    const Det *d;
    cv::Vec3d fwd, right;
    double fov, ppr;
  };
  int maxf = std::max(1, (int)this->property("max_faces").asInteger());
  double scale = this->property("crop_scale").asDouble();
  bool upright = this->property("upright").asBool();
  double sm = std::min(0.95, std::max(0.0, this->property("smoothing").asDouble()));
  this->frame_no++;

  std::vector<Cand> cands;
  for(int e = 0; e < s.eye_count; e++) {
    const vr::Eye &E = s.eyes[e];
    std::vector<const Det *> mine;
    for(const Det &d : dets)
      if(vr::eyeAt(s.eyes, s.eye_count, d.box.x + d.box.width / 2, d.box.y + d.box.height / 2) == e) mine.push_back(&d);
    std::sort(mine.begin(), mine.end(), [](const Det *a, const Det *b) { return a->box.area() > b->box.area(); });
    for(int k = 0; k < (int)mine.size() && k < maxf; k++) {
      const Det &d = *mine[k];
      auto ray = [&](double fx, double fy) {
        cv::Vec3d r;
        vr::toRay(E.lens, E.w, E.h, fx - E.x, fy - E.y, r);
        return r;
      };
      double cx = d.box.x + d.box.width / 2, cy = d.box.y + d.box.height / 2;
      Cand c;
      c.eye = e, c.rank = k, c.d = &d;
      c.fwd = ray(cx, cy);
      c.right = upright && d.has_lm ? ray(d.lm[1].x, d.lm[1].y) - ray(d.lm[0].x, d.lm[0].y) : cv::Vec3d(1, 0, 0);
      double ang = std::max(angleBetween(ray(d.box.x, cy), ray(d.box.x + d.box.width, cy)),
                            angleBetween(ray(cx, d.box.y), ray(cx, d.box.y + d.box.height)));
      c.fov = std::min(150 * kDeg, std::max(5 * kDeg, ang * scale));
      c.ppr = vr::pixelsPerRadian(E.lens, E.w, E.h, cx - E.x, cy - E.y);

      // steadier views: blend with the track's last view, unless it moved a lot
      auto it = this->tracks.find(d.id);
      if(it != this->tracks.end() && this->frame_no - it->second.seen <= 5 && sm > 0) {
        Track &t = it->second;
        bool jump = angleBetween(t.fwd, c.fwd) > 0.25 * t.fov || c.fov > t.fov * 1.5 || c.fov < t.fov / 1.5;
        if(!jump) {
          double a = 1 - sm;
          c.fwd = cv::normalize(t.fwd * (1 - a) + c.fwd * a);
          cv::Vec3d r = t.right * (1 - a) + c.right * a;
          if(cv::norm(r) > 1e-9) c.right = r;
          c.fov = t.fov * (1 - a) + c.fov * a;
        }
      }
      this->tracks[d.id] = {c.fwd, cv::normalize(c.right), c.fov, this->frame_no};
      cands.push_back(c);
    }
  }
  for(auto it = this->tracks.begin(); it != this->tracks.end();)
    if(this->frame_no - it->second.seen > 30)
      it = this->tracks.erase(it);
    else
      ++it;

  // both eyes of a face: same view size and roll (the eyes' axes are near parallel)
  if(s.eye_count == 2 && this->property("stereo_link").asBool()) {
    for(Cand &a : cands) {
      if(a.eye != 0) continue;
      for(Cand &b : cands) {
        if(b.eye != 1 || b.rank != a.rank) continue;
        double fov = std::max(a.fov, b.fov);
        cv::Vec3d r = cv::normalize(a.right) + cv::normalize(b.right);
        a.fov = b.fov = fov;
        if(cv::norm(r) > 1e-9) a.right = b.right = r;
      }
    }
  }

  // cell size: the source's resolution at the face, +25%
  std::string cs = this->property("cell_size").asString();
  int S = 256;
  if(cs != "auto") {
    S = std::max(64, atoi(cs.c_str()));
  } else {
    int cmax = std::max(256, (int)this->property("max_cell").asInteger());
    double need = 0;
    for(const Cand &c : cands) need = std::max(need, 2 * std::tan(c.fov / 2) * c.ppr * 1.25);
    // fixed steps of 128 px; grow at once, shrink only after the face stayed
    // small for a while: every size change resizes the atlas downstream
    int want = std::min(cmax, std::max(256, ((int)std::ceil(need) + 127) / 128 * 128));
    if(this->cell_size <= 0 || this->cell_size > cmax || want > this->cell_size) {
      this->cell_size = want;
      this->small_frames = 0;
    } else if(need < this->cell_size * 0.6 && !cands.empty()) {
      if(++this->small_frames > 50) this->cell_size = want, this->small_frames = 0;
    } else
      this->small_frames = 0;
    S = this->cell_size;
  }

  int rows = 1;
  for(const Cand &c : cands) rows = std::max(rows, c.rank + 1);
  s.atlas_w = S * s.eye_count;
  s.atlas_h = S * rows;
  for(const Cand &c : cands) {
    vr::Crop cr;
    cr.eye = c.eye;
    cr.face_id = c.d->id;
    cr.R = vr::lookAt(c.fwd, c.right);
    cr.tan_half = std::tan(c.fov / 2);
    cr.cell = S;
    cr.cell_x = c.eye * S;
    cr.cell_y = c.rank * S;
    double src_px = 2 * cr.tan_half * c.ppr;  // source pixels across the view (near its centre)
    cr.taps = std::max(1, std::min(3, (int)std::ceil(src_px / S - 0.05)));
    cr.bbox = vr::cellBounds(s, cr);
    // the face box in the cell
    const cv::Rect2f &b = c.d->box;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for(int i = 0; i < 9; i++) {
      double fx = b.x + b.width * (i % 3) / 2.0, fy = b.y + b.height * (i / 3) / 2.0, x, y;
      if(!vr::frameToCell(s, cr, fx, fy, x, y)) continue;
      x0 = std::min(x0, (float)x), y0 = std::min(y0, (float)y), x1 = std::max(x1, (float)x), y1 = std::max(y1, (float)y);
    }
    if(x1 > x0) cr.face_box = cv::Rect2f(x0, y0, x1 - x0, y1 - y0);
    s.crops.push_back(cr);
  }
}

void VRFaceUnwarpModule::publishFaces(const vr::CropSet &s, const std::vector<Det> &dets) {
  this->out_faces->lock();
  this->clearFaces();
  double AW = s.atlas_w, AH = s.atlas_h;
  for(const vr::Crop &c : s.crops) {
    const Det *d = nullptr;
    for(const Det &x : dets)
      if(x.id == c.face_id) d = &x;
    if(d == nullptr || c.face_box.width <= 0) continue;
    cv::Rect2f fb(c.face_box.x + c.cell_x, c.face_box.y + c.cell_y, c.face_box.width, c.face_box.height);
    DataGenericContainer *o = new DataGenericContainer();
    o->properties["implements"] = new Property("pos,size,face,landmarks");
    o->properties["id"] = new Property(d->id);
    o->properties["score"] = new Property(d->score);
    o->properties["x"] = new Property((fb.x + fb.width / 2) / AW);
    o->properties["y"] = new Property((fb.y + fb.height / 2) / AH);
    o->properties["width"] = new Property(fb.width / AW);
    o->properties["height"] = new Property(fb.height / AH);
    o->properties["face_x"] = new Property(fb.x / AW);
    o->properties["face_y"] = new Property(fb.y / AH);
    o->properties["eye"] = new Property(c.eye);
    if(d->has_lm) {
      static const char *names[5][2] = {{"left_eye_x", "left_eye_y"},
                                        {"right_eye_x", "right_eye_y"},
                                        {"nose_x", "nose_y"},
                                        {"mouth_left_x", "mouth_left_y"},
                                        {"mouth_right_x", "mouth_right_y"}};
      bool ok = true;
      double px[5], py[5];
      for(int j = 0; j < 5 && ok; j++) {
        ok = vr::frameToCell(s, c, d->lm[j].x, d->lm[j].y, px[j], py[j]);
        px[j] += c.cell_x, py[j] += c.cell_y;
      }
      if(ok) {
        for(int j = 0; j < 5; j++) {
          o->properties[names[j][0]] = new Property(px[j] / AW);
          o->properties[names[j][1]] = new Property(py[j] / AH);
        }
        o->properties["landmarks"] = new Property(1);
      }
    }
    o->properties["frame_width"] = new Property(s.atlas_w);
    o->properties["frame_height"] = new Property(s.atlas_h);
    this->faces.push_back(o);
  }
  this->out_faces->unlock();
}

void VRFaceUnwarpModule::drawPreview(const vr::CropSet &s, const FramePtr &f) {
  double k = std::min(1.0, 1440.0 / f->width());
  cv::Mat img = f->bgr(k).clone();
  if(img.empty()) return;
  int lw = std::max(1, (int)std::lround(img.cols / 900.0));
  auto P = [&](double fx, double fy) { return cv::Point((int)std::lround(fx * k), (int)std::lround(fy * k)); };
  for(int e = 0; e < s.eye_count; e++) {
    const vr::Eye &E = s.eyes[e];
    const vr::Lens &L = E.lens;
    cv::rectangle(img, P(E.x, E.y), P(E.x + E.w - 1, E.y + E.h - 1), cv::Scalar(255, 255, 255), lw);
    if(L.proj == vr::PROJ_FISHEYE || L.proj == vr::PROJ_EQUISOLID) {
      double ry = L.ry > 0 ? L.ry * E.h : L.rx * E.w;
      cv::ellipse(img, P(E.x + L.cx * E.w, E.y + L.cy * E.h), cv::Size((int)(L.rx * E.w * k), (int)(ry * k)), 0, 0, 360,
                  cv::Scalar(0, 200, 255), lw, cv::LINE_AA);
    }
    // 15° grid in the eye's own coordinates: meridians (pass 0) and parallels (pass 1)
    double span = L.proj == vr::PROJ_EQUIRECT && L.hfov > 180 ? 180 : 90;
    for(int pass = 0; pass < 2; pass++)
      for(double a = pass == 0 ? -span : -75; a <= (pass == 0 ? span : 75) + 1e-6; a += 15) {
        std::vector<cv::Point> line;
        auto flush = [&]() {
          if(line.size() > 1) cv::polylines(img, line, false, a == 0 ? cv::Scalar(0, 255, 255) : cv::Scalar(255, 200, 0), lw, cv::LINE_AA);
          line.clear();
        };
        double t0 = pass == 0 ? -90 : -span, t1 = pass == 0 ? 90 : span;
        for(double t = t0; t <= t1 + 1e-6; t += 2) {
          double lon = (pass == 0 ? a : t) * kDeg, lat = (pass == 0 ? t : a) * kDeg;
          cv::Vec3d r(std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon));
          double px, py;
          if(vr::fromRay(L, E.w, E.h, r, px, py))
            line.push_back(P(E.x + px, E.y + py));
          else
            flush();
        }
        flush();
      }
  }
  // face views: the cell border as it lies in the frame
  for(const vr::Crop &c : s.crops) {
    std::vector<cv::Point> poly;
    const int n = 16;
    for(int side = 0; side < 4; side++)
      for(int i = 0; i < n; i++) {
        double t = (double)i / n * c.cell, x = 0, y = 0;
        if(side == 0) x = t, y = 0;
        if(side == 1) x = c.cell, y = t;
        if(side == 2) x = c.cell - t, y = c.cell;
        if(side == 3) x = 0, y = c.cell - t;
        double fx, fy;
        if(vr::cellToFrame(s, c, x, y, fx, fy)) poly.push_back(P(fx, fy));
      }
    if(poly.size() > 2) cv::polylines(img, poly, true, cv::Scalar(0, 255, 0), lw + 1, cv::LINE_AA);
  }
  std::string txt = this->property("detected").asString();
  if(txt.empty()) txt = this->property("lens").asString() == "auto" ? "detecting lens..." : "manual lens";
  // ASCII only (Hershey fonts): drop the UTF-8 punctuation of the summary
  std::string ascii;
  for(size_t i = 0; i < txt.size(); i++) {
    unsigned char ch = txt[i];
    if(ch < 128)
      ascii += (char)ch;
    else if(ch == 0xC2 && i + 1 < txt.size() && (unsigned char)txt[i + 1] == 0xB7)
      ascii += '|', i++;
    else if(ch == 0xC2 && i + 1 < txt.size() && (unsigned char)txt[i + 1] == 0xB0)
      ascii += " deg", i++;
    else if(ch == 0xE2 && i + 2 < txt.size())
      ascii += '~', i += 2;
  }
  double fs = img.cols / 1800.0;
  cv::putText(img, ascii, cv::Point(10, (int)(30 * fs + 10)), cv::FONT_HERSHEY_SIMPLEX, fs, cv::Scalar(0, 0, 0), lw + 2, cv::LINE_AA);
  cv::putText(img, ascii, cv::Point(10, (int)(30 * fs + 10)), cv::FONT_HERSHEY_SIMPLEX, fs, cv::Scalar(255, 255, 255), lw, cv::LINE_AA);
  this->out_preview->lock();
  this->preview = img;
  this->out_preview->unlock();
  this->out_preview->push(&this->preview);
}

void VRFaceUnwarpModule::probeTick(const FramePtr &f) {
  if(this->property("detect_again").asBool()) {
    this->property("detect_again").set(false);
    this->probed_size = cv::Size();
    this->probe_frames.clear();
  }
  if(this->property("lens").asString() != "auto" || this->probe_running) return;
  cv::Size sz(f->width(), f->height());
  if(sz == this->probed_size) return;
  // a few frames spread over the first seconds
  if(this->frame_no % 12 != 0 && !this->probe_frames.empty()) return;
  double k = std::min(1.0, 1440.0 / f->width());
  cv::Mat img = f->bgr(k);
  if(img.empty()) return;
  this->probe_frames.push_back(img.clone());
  if(this->probe_frames.size() < 4) return;
  if(this->probe_thread.joinable()) this->probe_thread.join();
  std::vector<cv::Mat> fr;
  fr.swap(this->probe_frames);
  this->probe_running = true;
  this->probed_size = sz;
  this->property("detected").setInfo("detecting...");
  this->probe_thread = std::thread([this, fr]() {
    this->probe_result = vr::probe(fr);
    this->probe_done = true;
    this->probe_running = false;
  });
}

void VRFaceUnwarpModule::applyProbe() {
  if(!this->probe_done) return;
  if(this->probe_thread.joinable()) this->probe_thread.join();
  this->probe_done = false;
  const vr::ProbeResult &r = this->probe_result;
  if(!r.ok) {
    this->property("detected").setInfo("detection failed");
    return;
  }
  LOGM(MANTLE_INFO, "lens detected: " << r.summary);
  this->property("detected").setInfo(r.summary);
  if(this->property("lens").asString() != "auto") return;
  this->applying = true;
  this->property("layout").set(vr::layoutName(r.layout));
  std::string pj = vr::projName(r.lens.proj);
  if(pj == "equisolid") pj = "fisheye_equisolid";
  this->property("projection").set(pj);
  this->property("fov").set(r.lens.hfov);
  this->property("vfov").set(r.lens.proj == vr::PROJ_FLAT ? 0.0 : r.lens.vfov);
  this->property("circle_x").set(r.lens.cx);
  this->property("circle_y").set(r.lens.cy);
  this->property("circle_rx").set(r.lens.rx);
  this->property("circle_ry").set(r.lens.ry);
  this->applying = false;
}

void VRFaceUnwarpModule::update() {
  long seq = 0;
  std::vector<Det> raw;
  FramePtr f;
  {
    // which frame: the one the faces were found on
    std::lock_guard<std::mutex> lk(this->mtx);
    if(this->in_faces != nullptr) {
      if(!this->have_faces) return;
      raw = this->pending_faces;
      seq = this->pending_seq;
    }
    if(this->in_faces == nullptr && !this->frames.items.empty()) {
      seq = this->frames.items.back().first;
      f = this->frames.items.back().second;
    } else
      this->frames.pick(seq, f);
  }
  this->inputsCopied();
  if(!f) return;

  this->probeTick(f);
  this->applyProbe();

  double W = f->width(), H = f->height();
  std::vector<Det> dets = raw;
  for(Det &d : dets) {
    d.box = cv::Rect2f(d.box.x * (float)W, d.box.y * (float)H, d.box.width * (float)W, d.box.height * (float)H);
    for(int j = 0; j < 5; j++) d.lm[j] = cv::Point2f(d.lm[j].x * (float)W, d.lm[j].y * (float)H);
  }

  std::shared_ptr<vr::CropSet> s = std::make_shared<vr::CropSet>();
  s->frame = f;
  s->frame_w = (int)W, s->frame_h = (int)H;
  s->eye_count =
      vr::eyeRects(vr::layoutFromString(this->property("layout").asString()), this->lensFromProperties(), (int)W, (int)H, s->eyes);
  this->buildCrops(*s, dets);
  this->n_crops = (int)s->crops.size();

  cv::Mat atlas;
  if(!s->crops.empty()) {
    atlas = vr::gpuUnwarp(*s);
    if(atlas.empty()) {
      this->setError("GPU unwarp failed");
      return;
    }
  } else {
    atlas = cv::Mat::zeros(s->atlas_h, s->atlas_w, CV_8UC3);  // no face: keep the chain running
  }

  // crops and faces first, then the atlas they belong to (consumers pair by frame number)
  Module::setCurrentSeq(seq);
  this->publishFaces(*s, dets);
  this->out_crops->lock();
  this->crops = s;
  this->out_crops->unlock();
  this->out_crops->push(&this->crops);
  this->out_faces->push(&this->faces);
  this->out_atlas->lock();
  this->atlas = atlas;
  this->out_atlas->unlock();
  this->out_atlas->push(&this->atlas);
  if(this->out_preview->getObserverCount() > 0) this->drawPreview(*s, f);
}

std::string VRFaceUnwarpModule::statusText() {
  std::ostringstream oss;
  oss << this->n_crops << (this->n_crops == 1 ? " view" : " views");
  if(this->cell_size > 0) oss << " · " << this->cell_size << " px";
  if(this->probe_running) oss << " · detecting lens";
  return oss.str();
}

}  // namespace mantle
