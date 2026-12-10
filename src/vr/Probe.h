#pragma once

/*
 * Probe: guess the layout and lens of a video from a few of its frames.
 *  - layout: how alike the two halves (side by side) or the top and bottom are
 *  - lens: a black border around the picture = fisheye (an ellipse fitted to
 *    it gives the image circle); a filled eye = equirect (1:1 eye = 180°,
 *    2:1 mono = 360°); a plain 2D video = flat
 *  - fisheye FOV: points matched between the eyes must line up (epipolar
 *    constraint along the baseline) only at the right FOV; the FOV with the
 *    smallest error wins. Also checks the eye order (sbs vs sbs_rl).
 * Takes about a second; run it off the video thread.
 */

#include <string>
#include <vector>
#include "Projection.h"

namespace mantle {
namespace vr {

struct ProbeResult {
  bool ok = false;
  Layout layout = LAYOUT_MONO;
  Lens lens;
  bool vr = false;      // false: plain 2D video
  double fov_conf = 0;  // 0..1, how sure the FOV estimate is (stereo only)
  int matches = 0;      // stereo point matches used
  std::string summary;  // one line for the GUI
};

// frames: BGR images of the same video (any size)
ProbeResult probe(const std::vector<cv::Mat> &frames);

std::string layoutName(Layout l);
std::string projName(Proj p);

}  // namespace vr
}  // namespace mantle
