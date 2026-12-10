#pragma once

/*
 * Metal passes of the VR face modules (VrGpu.mm). Both read the source frame
 * straight from its GPU buffer (NV12 or BGRA), no CPU copy.
 */

#include "Projection.h"

namespace mantle {
namespace vr {

// Render every crop of s (from s.frame) into its cell of a new atlas image
// (BGR, s.atlas_w x s.atlas_h). Pixels outside the lens image are black.
// Empty on failure.
cv::Mat gpuUnwarp(const CropSet &s);

// Paste the atlas (BGR, atlas size) back into s.frame through the same
// crops, weighted by 'weight' (8-bit, 255 = atlas pixel): the atlas size or
// an integer fraction of it (a smooth map, sampled bilinearly).
// Returns a new full-resolution BGRA frame; null on failure.
FramePtr gpuRewarp(const CropSet &s, const cv::Mat &atlas, const cv::Mat &weight);

}  // namespace vr
}  // namespace mantle
