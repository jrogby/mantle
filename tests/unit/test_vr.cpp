/* VR projections: CPU round trips, and the Metal unwarp / rewarp against the CPU maths. */

#include "gpu_frames.h"
#include "test.h"
#include "vr/VrGpu.h"

using namespace mantle;
using namespace mantle::test;
using namespace mantle::vr;

namespace {

struct Setup {
  const char *name;
  Layout layout;
  Lens lens;
  int w, h;
};

Lens lens(Proj p, double hfov, double vfov) {
  Lens l;
  l.proj = p, l.hfov = hfov, l.vfov = vfov;
  return l;
}

std::vector<Setup> setups() {
  Lens oval = lens(PROJ_FISHEYE, 190, 190);
  oval.cx = 0.51, oval.cy = 0.49, oval.rx = 0.48, oval.ry = 0.46;
  return {{"equirect sbs", LAYOUT_SBS, lens(PROJ_EQUIRECT, 180, 180), 1024, 512},
          {"equirect tb", LAYOUT_TB, lens(PROJ_EQUIRECT, 180, 90), 512, 512},
          {"fisheye sbs_rl", LAYOUT_SBS_RL, lens(PROJ_FISHEYE, 190, 190), 1024, 512},
          {"fisheye oval", LAYOUT_SBS, oval, 1024, 512},
          {"equisolid sbs", LAYOUT_SBS, lens(PROJ_EQUISOLID, 180, 180), 1024, 512},
          {"flat mono", LAYOUT_MONO, lens(PROJ_FLAT, 90, 0), 640, 480}};
}

// smooth, different in every direction, so a wrong position shows as a wrong colour
cv::Mat gradient(int w, int h) {
  cv::Mat m(h, w, CV_8UC3);
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
      m.at<cv::Vec3b>(y, x) = cv::Vec3b(cv::saturate_cast<uchar>(255.0 * x / w), cv::saturate_cast<uchar>(255.0 * y / h),
                                        cv::saturate_cast<uchar>(127 + 100 * std::sin(x * 0.05) * std::cos(y * 0.04)));
  return m;
}

cv::Vec3d bilinear(const cv::Mat &m, double x, double y) {
  x = std::min(std::max(x - 0.5, 0.0), m.cols - 1.0), y = std::min(std::max(y - 0.5, 0.0), m.rows - 1.0);
  int x0 = (int)x, y0 = (int)y, x1 = std::min(x0 + 1, m.cols - 1), y1 = std::min(y0 + 1, m.rows - 1);
  double fx = x - x0, fy = y - y0;
  auto at = [&](int yy, int xx) { return cv::Vec3d(m.at<cv::Vec3b>(yy, xx)); };
  return (at(y0, x0) * (1 - fx) + at(y0, x1) * fx) * (1 - fy) + (at(y1, x0) * (1 - fx) + at(y1, x1) * fx) * fy;
}

CropSet cropSet(const Setup &s, const FramePtr &f) {
  CropSet cs;
  cs.frame = f, cs.frame_w = s.w, cs.frame_h = s.h;
  cs.eye_count = eyeRects(s.layout, s.lens, s.w, s.h, cs.eyes);
  for(int e = 0; e < cs.eye_count; e++) {
    Crop c;
    c.eye = e, c.cell = 128, c.cell_x = e * 128, c.tan_half = 0.35;
    c.R = lookAt(cv::Vec3d(0.25 - 0.4 * e, 0.15, 1), cv::Vec3d(1, 0.1, 0));
    c.bbox = cellBounds(cs, c);
    cs.crops.push_back(c);
  }
  cs.atlas_w = 128 * cs.eye_count, cs.atlas_h = 128;
  return cs;
}

}  // namespace

TEST(vr_ray_round_trip) {
  for(const Setup &s : setups()) {
    Eye eyes[2];
    eyeRects(s.layout, s.lens, s.w, s.h, eyes);
    int seen = 0;
    for(double py = 10.5; py < eyes[0].h; py += 37)
      for(double px = 10.5; px < eyes[0].w; px += 37) {
        cv::Vec3d ray;
        double x, y;
        if(!toRay(s.lens, eyes[0].w, eyes[0].h, px, py, ray)) continue;
        seen++;
        CHECK_NEAR(cv::norm(ray), 1, 1e-9, s.name);
        CHECK_MSG(fromRay(s.lens, eyes[0].w, eyes[0].h, ray, x, y), s.name << " at " << px << "," << py);
        CHECK_NEAR(std::hypot(x - px, y - py), 0, 1e-6, s.name << " at " << px << "," << py);
      }
    CHECK_MSG(seen > 20, s.name << ": " << seen << " points");
  }
}

TEST(vr_lens_anchor_points) {
  // the centre looks straight ahead; the right edge of a 180 degree lens looks right
  for(Proj p : {PROJ_EQUIRECT, PROJ_FISHEYE, PROJ_EQUISOLID}) {
    cv::Vec3d r;
    toRay(lens(p, 180, 180), 400, 400, 200, 200, r);
    CHECK_NEAR(cv::norm(r - cv::Vec3d(0, 0, 1)), 0, 1e-9, "proj " << p);
    toRay(lens(p, 180, 180), 400, 400, 400, 200, r);
    CHECK_NEAR(cv::norm(r - cv::Vec3d(1, 0, 0)), 0, 1e-6, "proj " << p);
  }
}

TEST(vr_eye_order) {
  Eye e[2];
  eyeRects(LAYOUT_SBS, Lens(), 200, 100, e);
  CHECK(e[0].x == 0 && e[1].x == 100);
  eyeRects(LAYOUT_SBS_RL, Lens(), 200, 100, e);
  CHECK(e[0].x == 100 && e[1].x == 0);
  eyeRects(LAYOUT_TB, Lens(), 200, 100, e);
  CHECK(e[0].y == 0 && e[1].y == 50);
}

TEST(vr_unwarp_matches_cpu) {
  requireGpu();
  for(const Setup &s : setups()) {
    cv::Mat src = gradient(s.w, s.h);
    CropSet cs = cropSet(s, bgraFrame(src));
    cv::Mat atlas = gpuUnwarp(cs);
    CHECK_MSG(atlas.size() == cv::Size(cs.atlas_w, cs.atlas_h), s.name);
    if(atlas.empty()) continue;
    double worst = 0;
    for(const Crop &c : cs.crops)
      for(int y = 0; y < c.cell; y++)
        for(int x = 0; x < c.cell; x++) {
          double fx, fy;
          cv::Vec3d want(0, 0, 0);
          if(cellToFrame(cs, c, x + 0.5, y + 0.5, fx, fy)) want = bilinear(src, fx, fy);
          worst = std::max(worst, cv::norm(cv::Vec3d(atlas.at<cv::Vec3b>(y, c.cell_x + x)) - want, cv::NORM_INF));
        }
    CHECK_MSG(worst <= 2.5, s.name << ": largest difference " << worst);
  }
}

TEST(vr_rewarp_places_the_crop) {
  requireGpu();
  for(const Setup &s : setups()) {
    cv::Mat src = gradient(s.w, s.h);
    CropSet cs = cropSet(s, bgraFrame(src));
    cv::Mat none(cs.atlas_h, cs.atlas_w, CV_8UC1, cv::Scalar(0)), full(cs.atlas_h, cs.atlas_w, CV_8UC1, cv::Scalar(255));
    cv::Mat flat(cs.atlas_h, cs.atlas_w, CV_8UC3, cv::Scalar(20, 220, 60));

    FramePtr same = gpuRewarp(cs, flat, none);
    CHECK_MSG(same != nullptr, s.name);
    if(!same) continue;
    CHECK_MSG(cv::norm(same->bgr(), src, cv::NORM_INF) <= 1, s.name << ": weight 0 changed the frame");

    // weight 255: inside a crop the flat colour, outside the source (a pixel of margin at the border)
    FramePtr painted = gpuRewarp(cs, flat, full);
    if(!painted) {
      CHECK_MSG(false, s.name);
      continue;
    }
    cv::Mat img = painted->bgr();
    int bad = 0, inside = 0;
    for(int y = 0; y < s.h; y++)
      for(int x = 0; x < s.w; x++) {
        int eye = eyeAt(cs.eyes, cs.eye_count, x + 0.5, y + 0.5);
        if(eye < 0) continue;
        const Crop &c = cs.crops[eye];
        double cx, cy;
        cv::Vec3d ray;
        bool in_lens = toRay(s.lens, cs.eyes[eye].w, cs.eyes[eye].h, x + 0.5 - cs.eyes[eye].x, y + 0.5 - cs.eyes[eye].y, ray);
        bool in = in_lens && frameToCell(cs, c, x + 0.5, y + 0.5, cx, cy);
        double d = in ? std::min({cx, cy, c.cell - cx, c.cell - cy}) : -1e9;  // distance inside the cell
        if(std::fabs(d) < 1) continue;
        if(d > 0) inside++;
        cv::Vec3b want = d > 0 ? cv::Vec3b(20, 220, 60) : src.at<cv::Vec3b>(y, x);
        if(cv::norm(cv::Vec3d(img.at<cv::Vec3b>(y, x)) - cv::Vec3d(want), cv::NORM_INF) > 1) bad++;
      }
    CHECK_MSG(inside > 500, s.name << ": " << inside << " pixels inside");
    CHECK_MSG(bad == 0, s.name << ": " << bad << " wrong pixels");
  }
}

TEST(vr_unwarp_rewarp_round_trip) {
  requireGpu();
  for(const Setup &s : setups()) {
    cv::Mat src = gradient(s.w, s.h);
    CropSet cs = cropSet(s, bgraFrame(src));
    cv::Mat atlas = gpuUnwarp(cs);
    // a weight map at 1/4 resolution, as VRFaceRewarp may pass
    FramePtr out = gpuRewarp(cs, atlas, cv::Mat(cs.atlas_h / 4, cs.atlas_w / 4, CV_8UC1, cv::Scalar(255)));
    CHECK_MSG(out != nullptr, s.name);
    if(out) {
      double d = cv::norm(out->bgr(), src, cv::NORM_INF);
      CHECK_MSG(d <= 6, s.name << ": largest difference " << d);
    }
  }
}
