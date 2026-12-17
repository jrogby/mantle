/*
 * ToneMap kernels: transfer functions against published reference levels, the
 * curves against their formulas or defining properties.
 */

#include "gpu_frames.h"
#include "modules/ToneMapGpu.h"
#include "test.h"

using namespace mantle;
using namespace mantle::test;

namespace {

const char *const kOpNames[] = {"none", "reinhard", "hable", "aces", "agx", "bt2390", "mobius"};

// SMPTE ST 2084 inverse EOTF
double pqSignal(double nits) {
  double y = std::pow(nits / 10000, 2610.0 / 16384);
  return std::pow((3424.0 / 4096 + 2413.0 / 128 * y) / (1 + 2392.0 / 128 * y), 2523.0 / 32);
}

double decode1886(double code) { return std::pow(code / 255, 2.4); }

ToneSource source(int transfer, int primaries = ToneSource::BT2020) {
  ToneSource s;
  s.transfer = transfer, s.primaries = primaries;
  return s;
}

// output code (0..255) of a flat grey signal; -1 if it is not grey
double greyOut(double signal, const ToneSource &s, const ToneParams &p) {
  FramePtr out = toneMap(greyFrame(signal), s, p);
  if(!out) return -1;
  cv::Vec3b c = out->bgr().at<cv::Vec3b>(8, 8);
  if(std::abs(c[0] - c[1]) > 1 || std::abs(c[2] - c[1]) > 1) return -1;
  return c[1];
}

double statNits(double signal, const ToneSource &s, const ToneParams &p) {
  std::vector<float> st;
  if(!toneStats(greyFrame(signal), s, p, 2, 2, st)) return -1;
  return st[0];
}

ToneParams params(int op, int mode = ToneParams::MAXRGB) {
  ToneParams p;
  p.op = op, p.mode = mode;
  return p;
}

}  // namespace

TEST(tonemap_transfer_reference_levels) {
  requireGpu();
  ToneParams p;
  for(double nits : {1.0, 10.0, 100.0, 203.0, 1000.0, 4000.0})
    CHECK_NEAR(statNits(pqSignal(nits), source(ToneSource::PQ), p), nits, nits * 0.02, "PQ");
  // BT.2408: HLG reference white is 75 % signal = 203 nits on a 1000 nit display
  CHECK_NEAR(statNits(0.75, source(ToneSource::HLG), p), 203, 4, "HLG 75 %");
  CHECK_NEAR(statNits(1.0, source(ToneSource::HLG), p), 1000, 10, "HLG 100 %");
  CHECK_NEAR(statNits(1.0, source(ToneSource::SDR, ToneSource::BT709), p), p.sdr_white, 1, "SDR white");
}

TEST(tonemap_sdr_passes_unchanged) {
  requireGpu();
  for(double s : {0.1, 0.25, 0.5, 0.75, 1.0})
    CHECK_NEAR(greyOut(s, source(ToneSource::SDR, ToneSource::BT709), params(ToneParams::NONE)), s * 255, 1.5, "signal " << s);
}

TEST(tonemap_curves_common) {
  requireGpu();
  ToneSource pq = source(ToneSource::PQ);
  for(int op = ToneParams::NONE; op <= ToneParams::MOBIUS; op++)
    for(int mode = ToneParams::RGB; mode <= ToneParams::MAXRGB; mode++) {
      ToneParams p = params(op, mode);
      CHECK_NEAR(greyOut(0, pq, p), 0, 2, kOpNames[op] << " black");
      double last = -1;
      for(int i = 0; i <= 16; i++) {
        double v = greyOut(i / 16.0 * pqSignal(p.peak), pq, p);
        CHECK_MSG(v >= 0, kOpNames[op] << " mode " << mode << ": failed or grey got a tint at step " << i);
        CHECK_MSG(v >= last - 0.5, kOpNames[op] << " mode " << mode << ": not monotonic at step " << i << ": " << last << " -> " << v);
        last = v;
      }
      CHECK_MSG(last >= 240, kOpNames[op] << " mode " << mode << ": peak only reaches " << last);
    }
}

TEST(tonemap_curve_formulas) {
  requireGpu();
  ToneSource pq = source(ToneSource::PQ);
  const double W = 203, P = 1000 / W;
  for(double nits : {5.0, 20.0, 50.0, 100.0, 203.0, 400.0, 800.0}) {
    double v = nits / W;
    CHECK_NEAR(greyOut(pqSignal(nits), pq, params(ToneParams::NONE)), 255 * std::pow(std::min(1.0, v), 1 / 2.4), 2, "none " << nits);
    CHECK_NEAR(decode1886(greyOut(pqSignal(nits), pq, params(ToneParams::REINHARD))), v * (1 + v / (P * P)) / (1 + v), 0.015,
               "reinhard " << nits);
    auto h = [](double x) { return (x * (0.15 * x + 0.05) + 0.004) / (x * (0.15 * x + 0.5) + 0.06) - 0.02 / 0.3; };
    CHECK_NEAR(decode1886(greyOut(pqSignal(nits), pq, params(ToneParams::HABLE))), h(2 * v) / h(2 * P), 0.015, "hable " << nits);
  }
  // these two leave everything below their knee alone and compress above it
  ToneParams mob = params(ToneParams::MOBIUS), itu = params(ToneParams::BT2390);
  for(double nits : {5.0, 20.0, 50.0}) {
    CHECK_NEAR(decode1886(greyOut(pqSignal(nits), pq, mob)), nits / W, 0.01, "mobius " << nits);
    CHECK_NEAR(decode1886(greyOut(pqSignal(nits), pq, itu)), nits / W, 0.01, "bt2390 " << nits);
  }
  CHECK(greyOut(pqSignal(203), pq, mob) < 250);
  CHECK(greyOut(pqSignal(203), pq, itu) < 250);
}

TEST(tonemap_exposure_is_in_light) {
  requireGpu();
  ToneSource pq = source(ToneSource::PQ);
  ToneParams p = params(ToneParams::NONE);
  p.exposure = 2;  // +1 EV
  CHECK_NEAR(greyOut(pqSignal(50), pq, p), greyOut(pqSignal(100), pq, params(ToneParams::NONE)), 2, "");
}

TEST(tonemap_srgb_output) {
  requireGpu();
  ToneParams p = params(ToneParams::NONE);
  p.output = 1;
  double v = 0.5;  // linear
  CHECK_NEAR(greyOut(pqSignal(v * 203), source(ToneSource::PQ), p), 255 * (1.055 * std::pow(v, 1 / 2.4) - 0.055), 2, "");
}

TEST(tonemap_saturation_zero_is_grey) {
  requireGpu();
  FramePtr f = yuvFrame(16, 16, true, BT2020, [](int, int) { return cv::Vec3d(110, 100, 160); });
  ToneParams p;
  auto spread = [&](float sat) {
    p.saturation = sat;
    FramePtr out = toneMap(f, source(ToneSource::PQ), p);
    if(!out) return -1;
    cv::Vec3b c = out->bgr().at<cv::Vec3b>(8, 8);
    return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]});
  };
  CHECK(spread(1) > 20);
  int grey = spread(0);
  CHECK_MSG(grey >= 0 && grey <= 1, "spread " << grey);
}
