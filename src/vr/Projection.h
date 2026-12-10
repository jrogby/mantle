#pragma once

/*
 * VR projection core: pixel <-> ray for the lens projections of VR video,
 * stereo layouts, and the face crops VRFaceUnwarp/VRFaceRewarp use.
 *
 * Conventions (ffmpeg v360): ray axes x right, y down, z forward. Pixel
 * coordinates are continuous with pixel centres at i + 0.5, relative to the
 * eye's rectangle. The Metal kernels (VrGpu.mm) use the same formulas: change
 * both together.
 */

#include <memory>
#include <string>
#include <vector>
#include "../Frame.h"
#include "../OpenCVCompat.h"

namespace mantle {
namespace vr {

enum Proj { PROJ_EQUIRECT = 0, PROJ_FISHEYE = 1, PROJ_EQUISOLID = 2, PROJ_FLAT = 3 };
enum Layout { LAYOUT_MONO = 0, LAYOUT_SBS = 1, LAYOUT_SBS_RL = 2, LAYOUT_TB = 3 };

Proj projFromString(const std::string &s);      // equirect, fisheye, equisolid, flat
Layout layoutFromString(const std::string &s);  // mono, sbs, sbs_rl, tb

// projection of one eye's image
struct Lens {
  Proj proj = PROJ_EQUIRECT;
  double hfov = 180, vfov = 180;       // degrees. equirect: both; flat: hfov (vfov 0 = from aspect); fisheye: hfov = circle fov
  // fisheye image circle: centre (fraction of eye width/height), radii (fraction of eye width / height).
  // ry 0 = round (ry follows rx); an oval circle comes from footage scaled to another aspect
  double cx = 0.5, cy = 0.5, rx = 0.5, ry = 0;
};

struct Eye {
  Lens lens;
  double x = 0, y = 0, w = 0, h = 0;  // rectangle in frame pixels
};

// eye-local pixel -> unit ray; false outside the lens image
bool toRay(const Lens &l, double w, double h, double px, double py, cv::Vec3d &ray);
// ray -> eye-local pixel; false if the lens does not see that direction
bool fromRay(const Lens &l, double w, double h, const cv::Vec3d &ray, double &px, double &py);
// local resolution at an eye pixel: pixels per radian
double pixelsPerRadian(const Lens &l, double w, double h, double px, double py);

// eye rectangles of a W x H frame; eyes[0] is the left eye. Returns the count (1 or 2)
int eyeRects(Layout layout, const Lens &lens, int W, int H, Eye eyes[2]);
// eye that contains frame point (fx, fy) in pixels, -1 if none
int eyeAt(const Eye *eyes, int count, double fx, double fy);

// a perspective view (virtual camera) around one face, rendered into a square cell of the atlas
struct Crop {
  int eye = 0;
  int face_id = 0;
  cv::Matx33d R = cv::Matx33d::eye();  // camera -> eye ray: ray = R * (u * tan_half, v * tan_half, 1)
  double tan_half = 0.5;               // tan(half the crop's field of view)
  int cell_x = 0, cell_y = 0, cell = 256;
  int taps = 1;          // supersampling per axis when the cell is coarser than the source
  cv::Rect bbox;         // frame pixels the crop covers
  cv::Rect2f face_box;   // the face inside the cell (cell pixels)
};

// everything VRFaceRewarp needs to put the atlas back into the frame it came from
struct CropSet {
  FramePtr frame;
  int frame_w = 0, frame_h = 0;
  Eye eyes[2];
  int eye_count = 1;
  std::vector<Crop> crops;
  int atlas_w = 0, atlas_h = 0;
};
typedef std::shared_ptr<const CropSet> CropSetPtr;

// cell pixel (cell-local) -> eye ray, and back
cv::Vec3d cellToRay(const Crop &c, double x, double y);
bool rayToCell(const Crop &c, const cv::Vec3d &ray, double &x, double &y);
// frame pixel -> cell pixel (cell-local) through the eye's lens, and back
bool frameToCell(const CropSet &s, const Crop &c, double fx, double fy, double &x, double &y);
bool cellToFrame(const CropSet &s, const Crop &c, double x, double y, double &fx, double &fy);
// frame pixels covered by the cell (sampled along its border)
cv::Rect cellBounds(const CropSet &s, const Crop &c);

// rotation whose z axis is 'forward' and whose x axis is as close as possible to 'right'
cv::Matx33d lookAt(const cv::Vec3d &forward, const cv::Vec3d &right);

}  // namespace vr
}  // namespace mantle
