/**
 * OpenCV 4.x Compatibility Header
 *
 * OpenCV 4.x reorganized headers. This file provides compatibility
 * by including the correct OpenCV 4.x headers.
 *
 * Old style (OpenCV 1.x - 3.x):
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility
 *
 * New style (OpenCV 4.x+):
 *   #include <opencv2/opencv.hpp>
 */

#ifndef _MOVID_OPENCV_COMPAT_H_
#define _MOVID_OPENCV_COMPAT_H_

// Include all necessary OpenCV 4.x headers
#include <opencv2/opencv.hpp>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/highgui.hpp>
#include <opencv2/video.hpp>
#include <opencv2/videoio.hpp>

// For backward compatibility with C API (if still needed)
// Note: C API is deprecated in OpenCV 4.x
using namespace cv;

#endif // _MOVID_OPENCV_COMPAT_H_
