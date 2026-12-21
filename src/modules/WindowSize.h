#pragma once

#include <string>

namespace mantle {

/* Content size (points) of the native window with this title, and its pixels per
   point (2 on Retina) in *backing; false if not found. */
bool getWindowContentSize(const std::string &title, int &width, int &height, double *backing = nullptr);

/* Largest window content size (points) that fits on the main screen; false if unknown. */
bool getScreenContentSize(int &width, int &height);

/* Show (regular app) or hide (accessory, no dock icon) the process in the Dock. */
void setDockIcon(bool visible);

/* Number of ImageDisplay windows currently open (ImageDisplayModule.cpp). */
int imageDisplayWindowCount();

}  // namespace mantle
