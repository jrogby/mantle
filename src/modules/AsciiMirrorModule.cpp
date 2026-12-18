/*
 * AsciiMirror: the picture drawn as text glyphs.
 *
 * Input 0 "image": camera image. Input 1 "faces": faces or gaze (optional).
 *
 * Styles:
 *   terminal - green-on-black ASCII art, faces in colour, the rest monochrome
 *   matrix   - columns of glyphs rain down; the picture's brightness lights
 *              them up so a face emerges from the rain
 *   color    - full-colour ASCII art
 * The gaze point (or the nose) is a spotlight: glyphs around it are inverted
 * (bright blocks) and a blink 'glitches' the screen: columns shear and
 * colours split for a moment.
 *
 * Glyphs are pre-rendered once into an atlas (one mask per character), so a
 * frame is just a brightness lookup and a masked colour fill per cell.
 */

#include <cmath>
#include "AsciiMirrorModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(AsciiMirror, "native",
               "Fun: the camera as live ASCII art or Matrix-style glyph rain in which your face appears; the spot you look at lights up "
               "and a blink glitches the screen. Connect FaceDetector 'faces' (or EyeTracker2 'gaze') and the tracker's 'source' image.");
MODULE_CLASSIFY(AsciiMirror, "face-fx", "cpu", "fx");

static const std::string RAMP = " .,:;-~=+*xoahkbdpqwmZO0QLCJUYXzcvunxrjft/\\|()1{}[]?#MW&8%B@$";

AsciiMirrorModule::AsciiMirrorModule() : FaceFxBase() {
  MODULE_INIT();
  this->cell_w = this->cell_h = 0;
  this->glitch = 0;
  this->properties["style"] = new Property("matrix", "Look of the output");
  this->properties["style"]->setChoices("matrix;terminal;color");
  this->properties["cell"] = new Property(10, "Glyph cell height in pixels (smaller = more detail, slower)");
  this->properties["cell"]->setMin(6);
  this->properties["cell"]->setMax(32);
  this->properties["contrast"] = new Property(1.4, "Brightness contrast of the glyph picture");
  this->properties["rain"] = new Property(1.0, "matrix: amount of falling rain (0 = none)");
  this->properties["spotlight"] = new Property(true, "Light up the glyphs where you look (gaze) or point your nose");
  this->properties["mirror"] = new Property(true, "Mirror the picture");
}

AsciiMirrorModule::~AsciiMirrorModule() {}

void AsciiMirrorModule::stop() {
  FaceFxBase::stop();
  this->drops.clear();
  this->spots.clear();
}

void AsciiMirrorModule::buildAtlas(int ch) {
  int cw = std::max(4, (int)(ch * 0.6));
  this->cell_w = cw;
  this->cell_h = ch;
  this->atlas.clear();
  double scale = ch / 26.0;  // FONT_HERSHEY_SIMPLEX is ~22 px tall at scale 1
  int thick = ch >= 14 ? 2 : 1;
  for(size_t i = 0; i < RAMP.size(); i++) {
    cv::Mat m = cv::Mat::zeros(ch, cw, CV_8U);
    std::string s(1, RAMP[i]);
    int base = 0;
    cv::Size ts = cv::getTextSize(s, cv::FONT_HERSHEY_SIMPLEX, scale, thick, &base);
    cv::putText(m, s, cv::Point((cw - ts.width) / 2, (ch + ts.height) / 2), cv::FONT_HERSHEY_SIMPLEX, scale, cv::Scalar(255), thick,
                cv::LINE_AA);
    this->atlas.push_back(m);
  }
  // order the ramp by actual ink so brightness maps to density
  std::vector<std::pair<double, int> > ink;
  for(size_t i = 0; i < this->atlas.size(); i++) ink.push_back(std::make_pair(cv::sum(this->atlas[i])[0], (int)i));
  std::sort(ink.begin(), ink.end());
  std::vector<cv::Mat> sorted;
  for(size_t i = 0; i < ink.size(); i++) sorted.push_back(this->atlas[ink[i].second]);
  this->atlas = sorted;
}

void AsciiMirrorModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  const int W = frame.cols, H = frame.rows;
  int ch = this->property("cell").asInteger();
  if(ch != this->cell_h || this->atlas.empty()) this->buildAtlas(ch);
  const int cw = this->cell_w;
  const int cols = W / cw, rows = H / ch;
  std::string style = this->property("style").asString();
  bool matrix = style == "matrix", color = style == "color";
  double contrast = this->property("contrast").asDouble();
  double rain_amt = matrix ? this->property("rain").asDouble() : 0;
  bool mirror = this->property("mirror").asBool();
  if(mirror) cv::flip(frame, frame, 1);

  // brightness per cell + face mask per cell
  cv::Mat small, gray;
  cv::resize(frame, small, cv::Size(cols, rows), 0, 0, cv::INTER_AREA);
  cv::cvtColor(small, gray, cv::COLOR_BGR2GRAY);
  cv::Mat facem = cv::Mat::zeros(rows, cols, CV_32F);
  std::vector<cv::Point2f> spots;
  bool blink_edge = false;
  std::map<int, bool> next_closed;
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    cv::Rect2f b = p.box;
    float bx = mirror ? W - b.x - b.width : b.x;
    cv::ellipse(facem,
                cv::RotatedRect(cv::Point2f((bx + b.width / 2) / cw, (b.y + b.height * 0.5f) / ch),
                                cv::Size2f(b.width * 1.15f / cw, b.height * 1.35f / ch), 0),
                cv::Scalar(1.0), cv::FILLED);
    cv::Point2f sp;
    if(p.has_gaze)
      sp = cv::Point2f((mirror ? p.gaze.x : 1 - p.gaze.x) * W, p.gaze.y * H);
    else if(p.has_nose)
      sp = cv::Point2f(mirror ? W - 1 - p.nose.x : p.nose.x, p.nose.y);
    else
      sp = cv::Point2f(bx + b.width / 2, b.y + b.height / 2);
    spots.push_back(sp);
    bool closed = p.blink || p.openness < 0.12;
    if(closed && !(this->spots.count(p.id) && this->spots[p.id])) blink_edge = true;
    next_closed[p.id] = closed;
  }
  this->spots.swap(next_closed);
  if(blink_edge) this->glitch = 1.f;
  this->glitch = std::max(0.f, this->glitch - (float)dt * 2.5f);
  if(!people.empty()) cv::GaussianBlur(facem, facem, cv::Size(0, 0), 1.5);

  // matrix rain: one drop per column, falling at its own speed with a trail
  if(matrix) {
    if((int)this->drops.size() != cols) {
      this->drops.assign(cols, Drop());
      for(int c = 0; c < cols; c++) {
        this->drops[c].y = this->rng.uniform(-(float)rows, (float)rows);
        this->drops[c].speed = this->rng.uniform(6.f, 22.f);
        this->drops[c].len = this->rng.uniform(5.f, 18.f);
      }
    }
    for(int c = 0; c < cols; c++) {
      Drop &d = this->drops[c];
      d.y += d.speed * (float)dt * (float)rain_amt;
      if(d.y - d.len > rows) {
        d.y = this->rng.uniform(-(float)rows * 0.5f, 0.f);
        d.speed = this->rng.uniform(6.f, 22.f);
        d.len = this->rng.uniform(5.f, 18.f);
      }
    }
  }

  cv::Mat out = cv::Mat::zeros(H, W, CV_8UC3);
  float spot_r = (float)std::min(W, H) * 0.12f;
  bool spotlight = this->property("spotlight").asBool();
  int n_glyph = (int)this->atlas.size();
  for(int r = 0; r < rows; r++) {
    for(int c = 0; c < cols; c++) {
      // glitch: shear whole rows sideways, split colours
      int cc = c;
      if(this->glitch > 0) {
        int band = (r * 7 + (int)(t * 40)) % 11;
        if(band < 3) cc = (c + (int)(this->glitch * this->glitch * 12 * (band - 1))) % cols;
        if(cc < 0) cc += cols;
      }
      float v = gray.at<uchar>(r, cc) / 255.f;
      v = std::min(1.f, std::max(0.f, (v - 0.5f) * (float)contrast + 0.5f));
      float face = facem.at<float>(r, cc);
      cv::Vec3b pix = small.at<cv::Vec3b>(r, cc);
      cv::Vec3f col;
      float bright = v;
      if(matrix) {
        const Drop &d = this->drops[c];
        float trail = 0;
        float dy = d.y - r;
        if(dy >= 0 && dy < d.len) trail = 1.f - dy / d.len;
        float head = (dy >= 0 && dy < 1) ? 1.f : 0.f;
        // rain lights the glyph; the picture decides how much (face gets a floor)
        float vf = std::min(1.f, v * (1.f + 0.8f * face) + 0.25f * face);  // the face is lit from within
        bright = std::min(1.f, trail * (0.25f + 0.75f * v) + vf * (0.2f + 0.8f * face) + head * 0.5f);
        col = cv::Vec3f(0.25f, 1.0f, 0.35f) * bright;
        if(head > 0) col = cv::Vec3f(0.85f, 1.f, 0.9f);
        if(face > 0.2f) col = col * (1 - face * 0.6f) + cv::Vec3f(pix[0], pix[1], pix[2]) * (face * 0.6f / 255.f) * (0.6f + 1.2f * vf);
      } else if(color) {
        col = cv::Vec3f(pix[0], pix[1], pix[2]) * (1.f / 255.f) * (0.6f + 0.6f * v);
      } else {
        // terminal: green phosphor, face in colour
        col = cv::Vec3f(0.3f, 1.0f, 0.4f) * bright;
        col = col * (1 - face) + cv::Vec3f(pix[0], pix[1], pix[2]) * (face / 255.f) * (0.7f + 0.5f * v);
      }
      // spotlight: inverted bright block cells around the gaze
      bool inv = false;
      if(spotlight) {
        cv::Point2f cp((c + 0.5f) * cw, (r + 0.5f) * ch);
        for(size_t s = 0; s < spots.size(); s++) {
          float d = (float)cv::norm(cp - spots[s]);
          if(d < spot_r) {
            float k = 1 - d / spot_r;
            col += cv::Vec3f(1, 1, 1) * (k * k * 0.9f);
            if(d < spot_r * 0.35f) inv = true;
          }
        }
      }
      if(this->glitch > 0.3f && ((r + c) % 5 == 0)) col = cv::Vec3f(col[2], col[0], col[1]);  // channel swap sparkle
      int gi = std::min(n_glyph - 1, (int)(bright * (n_glyph - 1) + 0.5f));
      if(matrix)
        gi = std::min(n_glyph - 1,
                      std::max(gi, 1 + (int)((r * 31 + c * 17 + (int)(t * 9)) % (n_glyph - 1))));  // rain uses random dense glyphs
      cv::Mat roi = out(cv::Rect(c * cw, r * ch, cw, ch));
      cv::Scalar sc(std::min(255.f, col[0] * 255), std::min(255.f, col[1] * 255), std::min(255.f, col[2] * 255));
      if(inv) {
        roi.setTo(sc);
        roi.setTo(cv::Scalar(0, 0, 0), this->atlas[gi]);
      } else
        roi.setTo(sc, this->atlas[gi]);
    }
  }
  frame = out;
}

}  // namespace mantle
