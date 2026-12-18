/*
 * ThermalScan: sci-fi thermal camera with target lock-on.
 *
 * Input 0 "image": camera image (best: the tracker's clean 'source').
 * Input 1 "faces": FaceDetector / MultiPersonTracker faces or EyeTracker2 gaze.
 *
 * - The picture becomes a false-colour "heat" image (inferno palette):
 *   luminance gives the cool background; faces are soft hot ellipses, eyes
 *   hottest. Grain, scanlines and a sweeping scan band sell the sensor look.
 * - Each face gets a lock-on reticle: brackets close in over lock_time, a
 *   rotating ring, a crosshair and a data panel (ID, lock %, estimated
 *   distance, gaze direction when gaze data is connected).
 * - HUD: frame corners, target count, clock and a radar showing each
 *   person's position and distance.
 */

#include <cmath>
#include <ctime>
#include <sstream>
#include <iomanip>
#include <functional>
#include "ThermalScanModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(
    ThermalScan, "native",
    "Fun: sci-fi thermal camera. Faces glow hot in a false-colour heat image and get an animated target lock-on with ID, distance and gaze "
    "readouts, plus a scan sweep and radar. Connect FaceDetector 'faces' (or EyeTracker2 'gaze') and the tracker's 'source' image.");
MODULE_CLASSIFY(ThermalScan, "face-fx", "cpu", "fx");

ThermalScanModule::ThermalScanModule() : FaceFxBase() {
  MODULE_INIT();
  this->properties["palette"] = new Property("inferno", "Heat colour palette");
  this->properties["palette"]->setChoices("inferno;jet;hot;plasma;turbo;bone");
  this->properties["face_heat"] = new Property(0.55, "How much hotter faces are than the background");
  this->properties["lock_time"] = new Property(0.9, "Seconds for a new target to lock");
  this->properties["hud"] = new Property(true, "Show the HUD (frame, radar, readouts)");
  this->properties["scanlines"] = new Property(true, "Sensor look: scanlines, grain and scan sweep");
  this->properties["hud_color"] = new Property("cyan", "HUD colour");
  this->properties["hud_color"]->setChoices("cyan;green;white;amber");
}

ThermalScanModule::~ThermalScanModule() {}

void ThermalScanModule::stop() {
  FaceFxBase::stop();
  this->targets.clear();
}

static int paletteCode(const std::string &p) {
  if(p == "jet") return cv::COLORMAP_JET;
  if(p == "hot") return cv::COLORMAP_HOT;
  if(p == "plasma") return cv::COLORMAP_PLASMA;
  if(p == "turbo") return cv::COLORMAP_TURBO;
  if(p == "bone") return cv::COLORMAP_BONE;
  return cv::COLORMAP_INFERNO;
}

static cv::Scalar hudColor(const std::string &c, double k = 1.0) {
  cv::Scalar s(255, 230, 60);  // cyan
  if(c == "green") s = cv::Scalar(90, 255, 120);
  if(c == "white") s = cv::Scalar(240, 240, 240);
  if(c == "amber") s = cv::Scalar(40, 190, 255);
  return s * k;
}

static void text(cv::Mat &img, const std::string &s, cv::Point p, double sz, cv::Scalar c, int th = 1) {
  static const cv::Point off[4] = {cv::Point(-1, 0), cv::Point(1, 0), cv::Point(0, -1), cv::Point(0, 1)};
  for(int i = 0; i < 4; i++)  // dark outline (same glyph width as the text)
    cv::putText(img, s, p + off[i], cv::FONT_HERSHEY_SIMPLEX, sz, cv::Scalar(0, 0, 0), th, cv::LINE_AA);
  cv::putText(img, s, p, cv::FONT_HERSHEY_SIMPLEX, sz, c, th, cv::LINE_AA);
}

static void bracket(cv::Mat &img, cv::Rect2f r, float len, cv::Scalar c, int th) {
  cv::Point2f pts[4] = {r.tl(), cv::Point2f(r.x + r.width, r.y), r.br(), cv::Point2f(r.x, r.y + r.height)};
  for(int i = 0; i < 4; i++) {
    cv::Point2f p = pts[i];
    float sx = (i == 0 || i == 3) ? 1.f : -1.f;
    float sy = (i < 2) ? 1.f : -1.f;
    cv::line(img, p, p + cv::Point2f(sx * len, 0), c, th, cv::LINE_AA);
    cv::line(img, p, p + cv::Point2f(0, sy * len), c, th, cv::LINE_AA);
  }
}

void ThermalScanModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  const int W = frame.cols, H = frame.rows;
  std::string hc = this->property("hud_color").asString();
  cv::Scalar ui = hudColor(hc), ui_dim = hudColor(hc, 0.55);
  double face_heat = this->property("face_heat").asDouble();
  double lock_time = std::max(0.05, this->property("lock_time").asDouble());
  bool fx = this->property("scanlines").asBool();
  float unit = std::max(0.6f, H / 480.f);

  // ---- heat image
  cv::Mat gray, heat;
  cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
  cv::GaussianBlur(gray, gray, cv::Size(0, 0), 2.5 * unit);  // thermal sensors are soft
  gray.convertTo(heat, CV_32F, 0.45 / 255.0, 0.05);
  cv::Mat body = cv::Mat::zeros(frame.size(), CV_32F);
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    cv::Point2f c(p.box.x + p.box.width / 2, p.box.y + p.box.height * 0.55f);
    cv::ellipse(body, cv::RotatedRect(c, cv::Size2f(p.box.width * 1.0f, p.box.height * 1.25f), 0), cv::Scalar(0.8), cv::FILLED);
    // neck/shoulders: warm mass below the face
    cv::ellipse(body,
                cv::RotatedRect(cv::Point2f(c.x, p.box.y + p.box.height * 1.9f), cv::Size2f(p.box.width * 2.4f, p.box.height * 1.3f), 0),
                cv::Scalar(0.5), cv::FILLED);
    if(p.has_eyes)
      for(int e = 0; e < 2; e++) cv::circle(body, p.eye[e], std::max(2, (int)(p.box.width * 0.07f)), cv::Scalar(1.2), cv::FILLED);
  }
  if(!people.empty()) {
    cv::GaussianBlur(body, body, cv::Size(0, 0), 9.0 * unit);
    // keep facial structure: modulate with the image detail
    heat += body.mul(heat * 0.6f + 0.55f) * face_heat;
  }
  if(fx) {
    cv::Mat noise(frame.size(), CV_32F);
    this->rng.fill(noise, cv::RNG::NORMAL, 0, 0.018);
    heat += noise;
    // scan band sweeping down
    float band_y = (float)std::fmod(t * 0.35, 1.3) * H - 0.15f * H;
    for(int y = std::max(0, (int)band_y - 40); y < std::min(H, (int)band_y + 4); y++) {
      float k = 1.f - (band_y - y) / 40.f;
      cv::Mat hr = heat.row(y);
      hr += 0.12f * k * k;
    }
  }
  cv::Mat heat8;
  heat.convertTo(heat8, CV_8U, 255.0);
  cv::applyColorMap(heat8, frame, paletteCode(this->property("palette").asString()));
  if(fx) {
    for(int y = 0; y < H; y += 3) {
      cv::Mat fr = frame.row(y);
      fr.convertTo(fr, -1, 0.78);
    }
  }

  // ---- targets
  std::map<int, Target> next;
  cv::Mat overlay = frame.clone();
  std::vector<std::function<void()> > later;  // crisp text, drawn after the translucent blend
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    Target tg = this->targets.count(p.id) ? this->targets[p.id] : Target();
    float k = 1.f - std::exp(-(float)dt * 12.f);
    tg.box = tg.has ? cv::Rect2f(tg.box.x + (p.box.x - tg.box.x) * k, tg.box.y + (p.box.y - tg.box.y) * k,
                                 tg.box.width + (p.box.width - tg.box.width) * k, tg.box.height + (p.box.height - tg.box.height) * k)
                    : p.box;
    tg.has = true;
    tg.lock = std::min(1.f, tg.lock + (float)(dt / lock_time));
    float l = tg.lock, e = 1.f - (1.f - l) * (1.f - l) * (1.f - l);
    bool locked = l >= 1.f;

    cv::Rect2f r = tg.box;
    cv::Point2f c(r.x + r.width / 2, r.y + r.height / 2);
    // brackets close in from 1.8x to 1.1x
    float s = 1.8f - 0.7f * e;
    cv::Rect2f rb(c.x - r.width * s / 2, c.y - r.height * s / 2, r.width * s, r.height * s);
    bool blinkon = locked || std::fmod(t * 8, 1.0) < 0.6;
    cv::Scalar col = locked ? ui : cv::Scalar(60, 60, 255);
    if(blinkon) bracket(frame, rb, std::min(rb.width, rb.height) * 0.22f, col, std::max(1, (int)(2 * unit)));

    // rotating segmented ring
    float rr = std::max(r.width, r.height) * 0.75f * s / 1.1f;
    double rot = t * (locked ? 40 : 160);
    for(int a = 0; a < 6; a++)
      cv::ellipse(overlay, c, cv::Size((int)rr, (int)rr), rot + a * 60, 0, 32, ui_dim, std::max(1, (int)(2 * unit)), cv::LINE_AA);
    // crosshair
    float ch = r.width * 0.12f;
    cv::line(frame, c - cv::Point2f(ch, 0), c - cv::Point2f(ch * 0.35f, 0), col, 1, cv::LINE_AA);
    cv::line(frame, c + cv::Point2f(ch, 0), c + cv::Point2f(ch * 0.35f, 0), col, 1, cv::LINE_AA);
    cv::line(frame, c - cv::Point2f(0, ch), c - cv::Point2f(0, ch * 0.35f), col, 1, cv::LINE_AA);
    cv::line(frame, c + cv::Point2f(0, ch), c + cv::Point2f(0, ch * 0.35f), col, 1, cv::LINE_AA);

    // eyes: tiny diamonds + gaze vector
    if(p.has_eyes)
      for(int e2 = 0; e2 < 2; e2++) {
        cv::Point2f q = p.eye[e2];
        float d = 4 * unit;
        std::vector<cv::Point> dm = {cv::Point(q.x, q.y - d), cv::Point(q.x + d, q.y), cv::Point(q.x, q.y + d), cv::Point(q.x - d, q.y)};
        cv::polylines(frame, dm, true, ui, 1, cv::LINE_AA);
        if(p.has_gaze) {
          cv::Point2f g((float)std::sin(p.yaw * CV_PI / 180), (float)-std::sin(p.pitch * CV_PI / 180));
          cv::arrowedLine(frame, q, q + g * r.width * 1.2f, ui, 1, cv::LINE_AA, 0, 0.2);
        }
      }

    // data panel to the side
    float est_cm = (0.9f * W) * 14.5f / std::max(1.f, r.width);  // ~14.5 cm face width, ~60 deg FOV
    bool right = c.x < W * 0.6f;
    cv::Point2f anchor(right ? rb.x + rb.width : rb.x, rb.y);
    cv::Point2f pa(anchor.x + (right ? 18 : -150) * unit, anchor.y - 10 * unit);
    cv::line(frame, anchor, cv::Point2f(right ? pa.x : pa.x + 140 * unit, pa.y + 4 * unit), ui_dim, 1, cv::LINE_AA);
    cv::rectangle(overlay, cv::Rect2f(pa.x - 4 * unit, pa.y - 2 * unit, 140 * unit, (p.has_gaze ? 72 : 56) * unit), cv::Scalar(30, 10, 0),
                  cv::FILLED);
    std::ostringstream o1, o2, o3, o4;
    o1 << "TARGET " << std::setw(2) << std::setfill('0') << p.id;
    o2 << (locked ? "LOCKED" : "ACQUIRING ") << (locked ? "" : std::to_string((int)(l * 100)) + "%");
    o3 << "RANGE " << (int)est_cm << " cm";
    double sz = 0.42 * unit;
    {
      std::string _s = o1.str();
      later.push_back([=, &frame]() { text(frame, _s, cv::Point((int)pa.x, (int)(pa.y + 14 * unit)), sz, ui, 1); });
    }
    {
      std::string _s = o2.str();
      later.push_back(
          [=, &frame]() { text(frame, _s, cv::Point((int)pa.x, (int)(pa.y + 30 * unit)), sz, locked ? ui : cv::Scalar(80, 80, 255), 1); });
    }
    {
      std::string _s = o3.str();
      later.push_back([=, &frame]() { text(frame, _s, cv::Point((int)pa.x, (int)(pa.y + 46 * unit)), sz, ui_dim, 1); });
    }
    if(p.has_gaze) {
      o4 << "GAZE " << std::showpos << (int)p.yaw << " " << (int)p.pitch << std::noshowpos << (p.blink ? " BLINK" : "");
      {
        std::string _s = o4.str();
        later.push_back([=, &frame]() { text(frame, _s, cv::Point((int)pa.x, (int)(pa.y + 62 * unit)), sz, ui_dim, 1); });
      }
    }
    next[p.id] = tg;
  }
  this->targets.swap(next);
  cv::addWeighted(overlay, 0.55, frame, 0.45, 0, frame);
  for(size_t i = 0; i < later.size(); i++) later[i]();

  if(!this->property("hud").asBool()) return;

  // ---- HUD
  int m = (int)(14 * unit), L = (int)(34 * unit);
  cv::Rect fr(m, m, W - 2 * m, H - 2 * m);
  bracket(frame, fr, (float)L, ui_dim, 1);
  std::ostringstream hdr;
  hdr << "THERMAL  //  " << people.size() << (people.size() == 1 ? " TARGET" : " TARGETS");
  text(frame, hdr.str(), cv::Point(m + 8, (int)(m + 20 * unit)), 0.5 * unit, ui, 1);
  std::time_t now = std::time(nullptr);
  char clock[32];
  std::strftime(clock, sizeof(clock), "%H:%M:%S", std::localtime(&now));
  std::ostringstream ms;
  ms << clock << "." << std::setw(2) << std::setfill('0') << (int)(std::fmod(t, 1.0) * 100);
  text(frame, ms.str(), cv::Point((int)(W - m - 110 * unit), (int)(m + 20 * unit)), 0.45 * unit, ui_dim, 1);
  // pulsing REC dot
  if(std::fmod(t, 1.0) < 0.6)
    cv::circle(frame, cv::Point((int)(W - m - 124 * unit), (int)(m + 15 * unit)), (int)(4 * unit), cv::Scalar(40, 40, 255), cv::FILLED,
               cv::LINE_AA);

  // radar: bottom right, people by horizontal position and distance
  int R = (int)(52 * unit);
  cv::Point rc(W - m - R - 8, H - m - R - 8);
  cv::circle(frame, rc, R, ui_dim, 1, cv::LINE_AA);
  cv::circle(frame, rc, R / 2, ui_dim, 1, cv::LINE_AA);
  cv::line(frame, rc - cv::Point(R, 0), rc + cv::Point(R, 0), ui_dim, 1, cv::LINE_AA);
  cv::line(frame, rc - cv::Point(0, R), rc + cv::Point(0, R), ui_dim, 1, cv::LINE_AA);
  double sw = t * 2.2;
  cv::Mat ov2 = frame.clone();
  cv::ellipse(ov2, rc, cv::Size(R, R), sw * 180 / CV_PI - 35, 0, 35, ui, cv::FILLED, cv::LINE_AA);
  cv::addWeighted(ov2, 0.25, frame, 0.75, 0, frame);
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    double est_cm = (0.9 * W) * 14.5 / std::max(1.f, p.box.width);
    double ang = ((p.box.x + p.box.width / 2) / W - 0.5) * (CV_PI / 3) - CV_PI / 2;  // ~60 deg FOV, up = forward
    double rad = std::min(1.0, est_cm / 250.0) * R;
    cv::Point bp(rc.x + (int)(std::cos(ang) * rad), rc.y + (int)(std::sin(ang) * rad));
    cv::circle(frame, bp, (int)(4 * unit), cv::Scalar(60, 60, 255), cv::FILLED, cv::LINE_AA);
    text(frame, std::to_string(p.id), bp + cv::Point((int)(6 * unit), (int)(4 * unit)), 0.35 * unit, ui, 1);
  }
  text(frame, "RANGE 2.5m", cv::Point(rc.x - R, rc.y + R + (int)(12 * unit)), 0.35 * unit, ui_dim, 1);
}

}  // namespace mantle
