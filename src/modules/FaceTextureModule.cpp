/*
 * FaceTexture: paints a picture onto every face, like the face lenses of the
 * phone apps. The picture lies in the UV layout of MediaPipe's canonical face
 * (FaceMeshData::UV): each mesh point has a fixed place in it, so the paint
 * stretches with the mouth and turns with the head.
 *
 * Input 0 "image": camera image (FaceDetector 'source').
 * Input 1 "faces": FaceMesh 'faces' (needs 'mesh478').
 *
 * The built-in pictures are drawn in code from the mesh's outlines, so they fit
 * any face. Own pictures: a PNG with alpha in the same layout; 'save_texture'
 * writes the current one as a starting point. The eyes and the inside of the
 * lips stay clear, so blinking and talking show through.
 *
 * Per face: the mesh's triangles are filled pixel by pixel with their texture
 * position (nearest triangle wins), the picture is sampled there once, and
 * mixed in; 'paint' keeps the light and shade of the skin.
 */

#include <algorithm>
#include <cmath>
#include <functional>
#include "FaceTextureModule.h"
#include "FaceMeshData.h"
#include "../Log.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(FaceTexture, "native",
               "Paints a picture onto the face that follows it: tiger, skull, clown, zombie, cyborg, makeup, or your own PNG. A few ms per "
               "face. Connect FaceMesh 'faces' and FaceDetector 'source'.");
MODULE_CLASSIFY(FaceTexture, "face-fx", "cpu", "face-edit, fx");

static void ft_changed(Property *, void *userdata) { static_cast<FaceTextureModule *>(userdata)->textureChanged(); }

static const int SIZE = 1024;

FaceTextureModule::FaceTextureModule() : FaceFxBase() {
  MODULE_INIT();
  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Image with painted faces (3-channel BGR)");
  if(this->input_infos.count(1)) this->input_infos[1]->setDescription("FaceMesh 'faces' (needs the mesh points)");
  this->properties["texture"] = new Property("tiger",
                                             "The picture: tiger, skull, clown, zombie, cyborg, makeup; grid shows the layout; image = "
                                             "the PNG in 'image'");
  this->properties["texture"]->setChoices("tiger;skull;clown;zombie;cyborg;makeup;grid;image");
  this->properties["texture"]->addCallback(ft_changed, this);
  this->properties["image"] = new Property("", "Own picture: PNG (with alpha) in MediaPipe's face UV layout, see 'save_texture'");
  this->properties["image"]->addCallback(ft_changed, this);
  this->properties["save_texture"] =
      new Property("", "Write the current picture to this PNG file (e.g. to paint your own over it), then this field empties");
  this->properties["mode"] = new Property("paint", "paint: keeps the light and shade of the skin; sticker: flat, as drawn");
  this->properties["mode"]->setChoices("paint;sticker");
  this->properties["opacity"] = new Property(0.9, "How much the picture covers the face 0..1");
  this->properties["opacity"]->setMin(0);
  this->properties["opacity"]->setMax(1);
  this->setPropertyGroup("Texture", {"texture", "image", "save_texture", "mode", "opacity"});
  this->addTriggerProperties();
}

FaceTextureModule::~FaceTextureModule() {}

std::string FaceTextureModule::statusText() {
  std::string s = std::to_string(this->shown) + (this->shown == 1 ? " face" : " faces") + " painted";
  if(this->no_mesh > 0) s += " · " + std::to_string(this->no_mesh) + " without mesh";
  return s;
}

// ---------------------------------------------------------------- pictures

namespace {

using namespace FaceMeshData;

cv::Point2f at(int k) { return cv::Point2f(UV[k][0] * SIZE, UV[k][1] * SIZE); }

template <size_t N>
std::vector<cv::Point> outline(const int (&points)[N], float grow = 1, cv::Point2f shift = cv::Point2f()) {
  cv::Point2f mid;
  for(int k : points) mid += at(k) * (1.f / N);
  std::vector<cv::Point> out;
  for(int k : points) out.push_back((mid + (at(k) - mid) * grow + shift) * 16);  // 4 bits of sub-pixel
  return out;
}

void fill(cv::Mat &m, const std::vector<cv::Point> &poly, const cv::Scalar &c) {
  cv::fillPoly(m, std::vector<std::vector<cv::Point> >{poly}, c, cv::LINE_AA, 4);
}

void line(cv::Mat &m, cv::Point2f a, cv::Point2f b, const cv::Scalar &c, int width) {
  cv::line(m, a * 16, b * 16, c, width, cv::LINE_AA, 4);
}

void dot(cv::Mat &m, cv::Point2f p, float r, const cv::Scalar &c) { cv::circle(m, p * 16, cvRound(r * 16), c, cv::FILLED, cv::LINE_AA, 4); }

// a pointed stripe from the edge of the face towards 'to'
void stripe(cv::Mat &m, cv::Point2f from, cv::Point2f to, float width, const cv::Scalar &c) {
  cv::Point2f d = to - from, n(-d.y, d.x);
  n *= width / std::max(1.f, (float)cv::norm(n));
  std::vector<cv::Point> p = {(from + n) * 16, (from + d * 0.55f + n * 0.6f) * 16, to * 16, (from + d * 0.5f - n * 0.4f) * 16,
                              (from - n) * 16};
  fill(m, p, c);
}

void blurAlpha(cv::Mat &bgra, double sigma) {
  std::vector<cv::Mat> ch;
  cv::split(bgra, ch);
  cv::GaussianBlur(ch[3], ch[3], cv::Size(), sigma);
  cv::merge(ch, bgra);
}

// paint (BGR, 8UC3) and how much of it (8UC1) -> BGRA
cv::Mat combine(const cv::Mat &paint, const cv::Mat &alpha) {
  std::vector<cv::Mat> ch;
  cv::split(paint, ch);
  ch.push_back(alpha);
  cv::Mat out;
  cv::merge(ch, out);
  return out;
}

// the whole face, fading at its edge
cv::Mat faceAlpha(double edge = 14) {
  cv::Mat a(SIZE, SIZE, CV_8U, cv::Scalar(0));
  fill(a, outline(FACE_OVAL, 0.97f), cv::Scalar(255));
  cv::GaussianBlur(a, a, cv::Size(), edge);
  return a;
}

cv::Mat tiger() {
  cv::Mat p(SIZE, SIZE, CV_8UC3, cv::Scalar(20, 120, 235));
  const cv::Scalar white(235, 240, 245), black(25, 20, 20);
  // light muzzle and cheeks, eye patches
  for(int k : {205, 425}) cv::ellipse(p, at(k) + cv::Point2f(0, 20), cv::Size(120, 105), 0, 0, 360, white, cv::FILLED, cv::LINE_AA);
  cv::ellipse(p, at(17) + cv::Point2f(0, 40), cv::Size(150, 110), 0, 0, 360, white, cv::FILLED, cv::LINE_AA);
  for(int k : {159, 386}) cv::ellipse(p, at(k) + cv::Point2f(0, -40), cv::Size(80, 45), 0, 0, 360, white, cv::FILLED, cv::LINE_AA);
  cv::GaussianBlur(p, p, cv::Size(), 9);
  // stripes from the edge in
  const cv::Point2f mid = at(168);
  const int forehead[] = {109, 67, 338, 297}, sides[] = {162, 127, 93, 132, 389, 356, 323, 361};
  for(int k : forehead) stripe(p, at(k), at(k) + (mid - at(k)) * 0.42f, 18, black);
  stripe(p, at(10), at(10) + (mid - at(10)) * 0.55f, 14, black);
  for(int k : sides) stripe(p, at(k), at(k) + (at(4) - at(k)) * 0.38f, 20, black);
  for(int k : {172, 397}) stripe(p, at(k), at(k) + (at(17) - at(k)) * 0.3f, 16, black);
  // nose, mouth line, eye liner, whisker dots
  fill(p, outline(RIGHT_EYE, 1.25f), black);
  fill(p, outline(LEFT_EYE, 1.25f), black);
  std::vector<cv::Point> nose = {at(98) * 16, at(327) * 16, at(2) * 16};
  fill(p, nose, black);
  dot(p, at(1), 24, black);
  line(p, at(2), at(0), black, 8);
  for(int side : {-1, 1})
    for(int r = 0; r < 3; r++)
      for(int c = 0; c < 3; c++) dot(p, at(side < 0 ? 206 : 426) + cv::Point2f(side * (c * 26.f - 8), r * 24.f - 20), 5, black);
  return combine(p, faceAlpha());
}

cv::Mat skull() {
  cv::Mat p(SIZE, SIZE, CV_8UC3, cv::Scalar(225, 235, 240));
  const cv::Scalar black(15, 15, 15), grey(140, 150, 155);
  // hollow cheeks and temples
  for(int k : {50, 280}) cv::ellipse(p, at(k) + cv::Point2f(0, 50), cv::Size(70, 110), 0, 0, 360, grey, cv::FILLED, cv::LINE_AA);
  for(int k : {54, 284}) cv::ellipse(p, at(k) + cv::Point2f(0, 40), cv::Size(60, 90), 0, 0, 360, grey, cv::FILLED, cv::LINE_AA);
  cv::GaussianBlur(p, p, cv::Size(), 30);
  // eye sockets, nose hole, teeth
  for(cv::Point2f c : {at(159) * 0.5f + at(145) * 0.5f, at(386) * 0.5f + at(374) * 0.5f})
    cv::ellipse(p, c * 16, cv::Size(115 * 16, 100 * 16), 0, 0, 360, black, cv::FILLED, cv::LINE_AA, 4);
  std::vector<cv::Point> nose = {at(98) * 16, (at(4) + cv::Point2f(0, -40)) * 16, at(327) * 16, at(2) * 16};
  fill(p, nose, black);
  fill(p, outline(LIPS_OUTER, 1.15f), cv::Scalar(205, 215, 220));
  cv::Point2f l = at(61), r = at(291);
  line(p, l, r, black, 5 * 16 / 16);
  for(int k = 0; k <= 8; k++) {
    cv::Point2f x = l + (r - l) * (k / 8.f);
    line(p, x + cv::Point2f(0, -38), x + cv::Point2f(0, 38), black, 4);
  }
  cv::GaussianBlur(p, p, cv::Size(), 1.2);
  return combine(p, faceAlpha());
}

cv::Mat clown() {
  cv::Mat p(SIZE, SIZE, CV_8UC3, cv::Scalar(245, 248, 250));
  const cv::Scalar red(40, 30, 220), blue(200, 90, 30), black(20, 20, 20);
  for(int k : {205, 425}) dot(p, at(k), 55, cv::Scalar(140, 140, 250));
  cv::GaussianBlur(p, p, cv::Size(), 18);
  fill(p, outline(LIPS_OUTER, 1.6f, cv::Point2f(0, -6)), red);
  for(int side = 0; side < 2; side++) {
    cv::Point2f e = side ? at(386) : at(159), d(0, 120);
    std::vector<cv::Point> diamond = {(e - d) * 16, (e + cv::Point2f(36, 0)) * 16, (e + d * 0.8f) * 16, (e + cv::Point2f(-36, 0)) * 16};
    fill(p, diamond, blue);
  }
  fill(p, outline(RIGHT_EYEBROW, 1.1f, cv::Point2f(0, -30)), black);
  fill(p, outline(LEFT_EYEBROW, 1.1f, cv::Point2f(0, -30)), black);
  dot(p, at(1) + cv::Point2f(0, 10), 62, red);
  dot(p, at(1) + cv::Point2f(-18, -10), 14, cv::Scalar(200, 200, 255));
  return combine(p, faceAlpha());
}

cv::Mat zombie() {
  cv::Mat p(SIZE, SIZE, CV_8UC3, cv::Scalar(120, 150, 125)), noise(SIZE / 16, SIZE / 16, CV_8UC3);
  cv::RNG rng(7);
  rng.fill(noise, cv::RNG::UNIFORM, cv::Scalar(-40, -40, -40), cv::Scalar(40, 40, 40));
  cv::resize(noise, noise, p.size(), 0, 0, cv::INTER_CUBIC);
  cv::add(p, noise, p, cv::noArray(), CV_8U);
  for(int k : {159, 386, 145, 374}) dot(p, at(k), 70, cv::Scalar(70, 40, 60));
  for(int k = 0; k < 9; k++)
    dot(p, cv::Point2f(rng.uniform(250, 780), rng.uniform(150, 900)), rng.uniform(15, 40), cv::Scalar(40, 50, 120));
  cv::GaussianBlur(p, p, cv::Size(), 14);
  // veins and a scar
  for(int k = 0; k < 14; k++) {
    cv::Point2f a(rng.uniform(150, 870), rng.uniform(120, 900));
    for(int s = 0; s < 6; s++) {
      cv::Point2f b = a + cv::Point2f(rng.uniform(-30, 30), rng.uniform(-30, 30));
      line(p, a, b, cv::Scalar(90, 60, 90), 3);
      a = b;
    }
  }
  cv::Point2f a = at(54) + cv::Point2f(40, 40), b = at(205);
  line(p, a, b, cv::Scalar(40, 40, 110), 7);
  for(int k = 1; k < 8; k++) {
    cv::Point2f c = a + (b - a) * (k / 8.f), n(-(b - a).y, (b - a).x);
    n *= 18 / cv::norm(n);
    line(p, c - n, c + n, cv::Scalar(30, 30, 60), 4);
  }
  fill(p, outline(LIPS_OUTER), cv::Scalar(90, 60, 80));
  return combine(p, faceAlpha());
}

cv::Mat cyborg() {
  cv::Mat p(SIZE, SIZE, CV_8UC3, cv::Scalar(0, 0, 0)), a = faceAlpha();
  // the person's left half is metal (image right): a brushed grey with panel lines and rivets
  for(int y = 0; y < SIZE; y++)
    for(int x = SIZE / 2; x < SIZE; x++) {
      int g = 150 + (int)(40 * std::sin(y * 0.05 + x * 0.002)) + (x * 7 + y * 13) % 9;
      p.at<cv::Vec3b>(y, x) = cv::Vec3b(g + 12, g + 6, g);
    }
  for(int y = 180; y < SIZE; y += 150) line(p, cv::Point2f(SIZE / 2.f, y), cv::Point2f(SIZE, y + 30.f), cv::Scalar(60, 60, 60), 4);
  for(int x = 640; x < SIZE; x += 150) line(p, cv::Point2f(x, 0), cv::Point2f(x, SIZE), cv::Scalar(60, 60, 60), 4);
  for(int y = 200; y < SIZE; y += 150)
    for(int x = 600; x < SIZE; x += 150) dot(p, cv::Point2f(x, y), 7, cv::Scalar(220, 220, 225));
  // glowing ring around the eye
  cv::Point2f e = at(386) * 0.5f + at(374) * 0.5f;
  cv::Mat glow(SIZE, SIZE, CV_8UC3, cv::Scalar(0, 0, 0));
  cv::circle(glow, e * 16, 95 * 16, cv::Scalar(40, 40, 255), 22, cv::LINE_AA, 4);
  cv::GaussianBlur(glow, glow, cv::Size(), 12);
  cv::add(p, glow, p);
  cv::circle(p, e * 16, 95 * 16, cv::Scalar(150, 150, 255), 6, cv::LINE_AA, 4);
  // keep only that half, with a jagged seam down the middle
  cv::Mat half(SIZE, SIZE, CV_8U, cv::Scalar(0));
  std::vector<cv::Point> seam;
  for(int y = 0; y <= SIZE; y += 40) seam.push_back(cv::Point(SIZE / 2 + ((y / 40) % 2 ? 14 : -14), y) * 16);
  seam.push_back(cv::Point(SIZE, SIZE) * 16);
  seam.push_back(cv::Point(SIZE, 0) * 16);
  fill(half, seam, cv::Scalar(255));
  cv::multiply(a, half, a, 1.0 / 255);
  return combine(p, a);
}

cv::Mat makeup() {
  cv::Mat p(SIZE, SIZE, CV_8UC3, cv::Scalar(0, 0, 0)), a(SIZE, SIZE, CV_8U, cv::Scalar(0));
  auto layer = [&](const std::function<void(cv::Mat &, cv::Mat &)> &draw, double blur) {
    cv::Mat lp(SIZE, SIZE, CV_8UC3, cv::Scalar(0, 0, 0)), la(SIZE, SIZE, CV_8U, cv::Scalar(0));
    draw(lp, la);
    if(blur > 0) cv::GaussianBlur(la, la, cv::Size(), blur);
    lp.copyTo(p, la);
    cv::max(a, la, a);
  };
  // eye shadow between eye and brow, blush, lipstick, eyeliner
  layer(
      [](cv::Mat &lp, cv::Mat &la) {
        lp.setTo(cv::Scalar(130, 60, 120));
        fill(la, outline(RIGHT_EYE, 1.45f, cv::Point2f(0, -26)), cv::Scalar(130));
        fill(la, outline(LEFT_EYE, 1.45f, cv::Point2f(0, -26)), cv::Scalar(130));
      },
      12);
  layer(
      [](cv::Mat &lp, cv::Mat &la) {
        lp.setTo(cv::Scalar(130, 110, 235));
        for(int k : {50, 280}) dot(la, at(k), 70, cv::Scalar(90));
      },
      30);
  layer(
      [](cv::Mat &lp, cv::Mat &la) {
        lp.setTo(cv::Scalar(45, 25, 185));
        fill(la, outline(LIPS_OUTER), cv::Scalar(200));
      },
      1.5);
  layer(
      [](cv::Mat &lp, cv::Mat &la) {
        lp.setTo(cv::Scalar(20, 15, 15));
        for(const int *eye : {RIGHT_EYE, LEFT_EYE}) {
          std::vector<cv::Point> upper;
          for(int i = 3; i <= 10; i++) upper.push_back(at(eye[i]) * 16);
          cv::polylines(la, upper, false, cv::Scalar(230), 5 * 16 / 16, cv::LINE_AA, 4);
        }
      },
      0.8);
  return combine(p, a);
}

cv::Mat grid() {
  cv::Mat p(SIZE, SIZE, CV_8UC3, cv::Scalar(60, 60, 60));
  for(int y = 0; y < 8; y++)
    for(int x = 0; x < 8; x++)
      if((x + y) % 2) cv::rectangle(p, cv::Rect(x * 128, y * 128, 128, 128), cv::Scalar(110, 110, 110), cv::FILLED);
  for(const int (&t)[3] : TRIANGLES)
    for(int k = 0; k < 3; k++) line(p, at(t[k]), at(t[(k + 1) % 3]), cv::Scalar(255, 230, 120), 1);
  for(int k : {1, 10, 152, 234, 454, 33, 263, 61, 291})
    cv::putText(p, std::to_string(k), at(k) + cv::Point2f(4, -4), cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(80, 220, 255), 1, cv::LINE_AA);
  return combine(p, faceAlpha(2));
}

}  // namespace

void FaceTextureModule::makeTexture() {
  this->dirty = false;
  std::string name = this->property("texture").asString();
  cv::Mat t;
  if(name == "image") {
    std::string file = this->property("image").asString();
    cv::Mat img = file.empty() ? cv::Mat() : cv::imread(Utils::resolvePath(file), cv::IMREAD_UNCHANGED);
    if(img.empty()) {
      this->setError(file.empty() ? "texture = image: choose a PNG in 'image'" : "Unable to read " + file);
      this->texture.release();
      return;
    }
    if(img.channels() == 1) cv::cvtColor(img, img, cv::COLOR_GRAY2BGRA);
    if(img.channels() == 3) cv::cvtColor(img, img, cv::COLOR_BGR2BGRA);
    if(img.depth() != CV_8U) img.convertTo(img, CV_8U, 1.0 / 257);
    cv::resize(img, t, cv::Size(SIZE, SIZE), 0, 0, cv::INTER_AREA);
  } else {
    t = name == "skull"    ? skull()
        : name == "clown"  ? clown()
        : name == "zombie" ? zombie()
        : name == "cyborg" ? cyborg()
        : name == "makeup" ? makeup()
        : name == "grid"   ? grid()
                           : tiger();
  }
  if(name != "grid") {
    // the eyes and the inside of the lips stay clear
    cv::Mat holes(SIZE, SIZE, CV_8U, cv::Scalar(255));
    fill(holes, outline(RIGHT_EYE, 1.05f), cv::Scalar(0));
    fill(holes, outline(LEFT_EYE, 1.05f), cv::Scalar(0));
    fill(holes, outline(LIPS_INNER, 1.0f), cv::Scalar(0));
    cv::GaussianBlur(holes, holes, cv::Size(), 2);
    std::vector<cv::Mat> ch;
    cv::split(t, ch);
    cv::multiply(ch[3], holes, ch[3], 1.0 / 255);
    cv::merge(ch, t);
  }
  this->texture = t;
}

// ---------------------------------------------------------------- drawing

void FaceTextureModule::paint(cv::Mat &frame, const std::vector<cv::Point3f> &m, double opacity, bool shade) {
  float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
  for(int k = 0; k < FACE_POINTS; k++) {
    x0 = std::min(x0, m[k].x), x1 = std::max(x1, m[k].x);
    y0 = std::min(y0, m[k].y), y1 = std::max(y1, m[k].y);
  }
  cv::Rect box = cv::Rect(cv::Point(cvFloor(x0) - 1, cvFloor(y0) - 1), cv::Point(cvCeil(x1) + 2, cvCeil(y1) + 2)) &
                 cv::Rect(0, 0, frame.cols, frame.rows);
  if(box.width < 4 || box.height < 4) return;

  // texture position of every pixel the mesh covers, nearest triangle first
  cv::Mat map(box.size(), CV_32FC2, cv::Scalar(-1, -1)), depth(box.size(), CV_32F, cv::Scalar(1e9f));
  cv::Mat cover(box.size(), CV_8U, cv::Scalar(0));
  for(const int (&t)[3] : TRIANGLES) {
    cv::Point2f p[3];
    for(int k = 0; k < 3; k++) p[k] = cv::Point2f(m[t[k]].x - box.x, m[t[k]].y - box.y);
    float area = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
    if(std::fabs(area) < 1e-3f) continue;
    int ax = std::max(0, cvFloor(std::min({p[0].x, p[1].x, p[2].x}))),
        bx = std::min(box.width - 1, cvCeil(std::max({p[0].x, p[1].x, p[2].x})));
    int ay = std::max(0, cvFloor(std::min({p[0].y, p[1].y, p[2].y}))),
        by = std::min(box.height - 1, cvCeil(std::max({p[0].y, p[1].y, p[2].y})));
    for(int y = ay; y <= by; y++) {
      cv::Vec2f *mp = map.ptr<cv::Vec2f>(y);
      float *dp = depth.ptr<float>(y);
      uchar *cp = cover.ptr<uchar>(y);
      for(int x = ax; x <= bx; x++) {
        float px = x + 0.5f, py = y + 0.5f;  // pixel centre
        float w0 = ((p[1].x - px) * (p[2].y - py) - (p[2].x - px) * (p[1].y - py)) / area;
        float w1 = ((p[2].x - px) * (p[0].y - py) - (p[0].x - px) * (p[2].y - py)) / area;
        float w2 = 1 - w0 - w1;
        if(w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
        float z = w0 * m[t[0]].z + w1 * m[t[1]].z + w2 * m[t[2]].z;
        if(z >= dp[x]) continue;
        dp[x] = z;
        mp[x] = cv::Vec2f((w0 * UV[t[0]][0] + w1 * UV[t[1]][0] + w2 * UV[t[2]][0]) * SIZE - 0.5f,
                          (w0 * UV[t[0]][1] + w1 * UV[t[1]][1] + w2 * UV[t[2]][1]) * SIZE - 0.5f);
        cp[x] = 255;
      }
    }
  }
  cv::Mat tex;
  cv::remap(this->texture, tex, map, cv::noArray(), cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(0, 0, 0, 0));
  // soften the outline where the face turns away
  cv::GaussianBlur(cover, cover, cv::Size(3, 3), 0.7);

  cv::Mat area = frame(box), gray;
  float mean = 128;
  if(shade) {
    cv::cvtColor(area, gray, cv::COLOR_BGR2GRAY);
    cv::GaussianBlur(gray, gray, cv::Size(), 2);
    mean = std::max(20.0, cv::mean(gray, cover)[0]);
  }
  for(int y = 0; y < box.height; y++) {
    cv::Vec3b *f = area.ptr<cv::Vec3b>(y);
    const cv::Vec4b *s = tex.ptr<cv::Vec4b>(y);
    const uchar *c = cover.ptr<uchar>(y), *g = shade ? gray.ptr<uchar>(y) : nullptr;
    for(int x = 0; x < box.width; x++) {
      float a = s[x][3] * c[x] * (float)opacity / (255.f * 255.f);
      if(a <= 0.002f) continue;
      // paint: the paint gets the skin's light and shade (relative to the face's mean)
      float light = shade ? std::min(1.6f, std::max(0.35f, g[x] / mean)) : 1.f;
      for(int k = 0; k < 3; k++) f[x][k] = cv::saturate_cast<uchar>(f[x][k] + (s[x][k] * light - f[x][k]) * a);
    }
  }
}

void FaceTextureModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  std::string save = this->property("save_texture").asString();
  if(this->dirty) this->makeTexture();
  if(!save.empty() && !this->texture.empty()) {
    if(!cv::imwrite(Utils::resolvePath(save), this->texture)) this->setError("Unable to write " + save);
    this->property("save_texture").set(std::string());
  }
  int done = 0, missing = 0;
  if(!this->texture.empty()) {
    bool shade = this->property("mode").asString() == "paint";
    double opacity = this->property("opacity").asDouble();
    for(const Person &p : people) {
      if(p.mesh.empty()) {
        missing++;
        continue;
      }
      double k = opacity * p.pose_weight;
      if(k < 0.005) continue;
      this->paint(frame, p.mesh, std::min(1.0, k), shade);
      done++;
    }
  }
  this->shown = done;
  this->no_mesh = missing;
}

}  // namespace mantle
