#pragma once

/*
 * ToneMapGpu: HDR -> SDR tone mapping of a Frame in one Metal pass, plus a
 * small statistics pass (scene luminance on a coarse grid) for automatic
 * exposure and dynamic peak detection. Used by ToneMapModule.
 */

#include <string>
#include <vector>
#include "../Frame.h"

namespace mantle {

// the colour of a frame, from its pixel buffer's tags
struct ToneSource {
  enum Transfer { SDR = 0, PQ = 1, HLG = 2 };
  enum Primaries { BT709 = 0, BT2020 = 1, P3 = 2 };
  int transfer = SDR;
  int primaries = BT709;
  float max_cll = 0;         // content light level (nits), 0 = not tagged
  float mastering_max = 0;   // mastering display peak (nits), 0 = not tagged
  std::string name() const;  // e.g. "PQ BT.2020"
};
ToneSource toneSourceOf(const FramePtr &f);

struct ToneParams {
  enum Op { NONE = 0, REINHARD, HABLE, ACES, AGX, BT2390, MOBIUS };
  enum Mode { RGB = 0, LUMA, MAXRGB };
  int op = BT2390;
  int mode = MAXRGB;      // how curve operators treat colour (aces / agx are always per channel)
  int gamut = 1;          // 0 clip, 1 compress (desaturate to the BT.709 boundary)
  int output = 0;         // 0 BT.1886 (gamma 2.4), 1 sRGB
  float exposure = 1;     // linear gain (2^EV)
  float sdr_white = 203;  // nits shown as SDR white (BT.2408 reference white)
  float peak = 1000;      // source peak (nits) the curves roll off to
  float hlg_peak = 1000;  // HLG nominal display peak (nits)
  float knee = 0.3f;      // mobius: start of the roll-off (relative to SDR white)
  float contrast = 1;     // around mid grey, before the curve
  float saturation = 1;   // after the curve
};

// (luminance, max RGB) in nits (BT.709 linear, before exposure) of gw x gh
// grid cells: mean luminance and peak max RGB of 4 x 4 samples per cell
bool toneStats(const FramePtr &f, const ToneSource &src, const ToneParams &p, int gw, int gh, std::vector<float> &out);
// new BGRA SDR frame of the same size, null on failure
FramePtr toneMap(const FramePtr &f, const ToneSource &src, const ToneParams &p);

}  // namespace mantle
