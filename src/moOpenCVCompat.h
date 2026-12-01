/**
 * OpenCV headers used by movid.
 *
 * movid targets OpenCV 5.x only. Notes on what moved in 5.x:
 *   - geometry functions (boundingRect, convexHull, ...) -> opencv2/geometry.hpp
 *   - CascadeClassifier -> opencv_contrib xobjdetect (included where needed)
 */

#ifndef _MOVID_OPENCV_COMPAT_H_
#define _MOVID_OPENCV_COMPAT_H_

#include <opencv2/opencv.hpp>

#if CV_VERSION_MAJOR < 5
#error "movid requires OpenCV 5.x"
#endif

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/highgui.hpp>
#include <opencv2/geometry.hpp>
#include <opencv2/video.hpp>
#include <opencv2/videoio.hpp>

using namespace cv;

#endif // _MOVID_OPENCV_COMPAT_H_
