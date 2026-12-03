#ifndef MO_WINDOW_SIZE_H
#define MO_WINDOW_SIZE_H

#include <string>

/* Content size (points) of the native window with this title; false if not found. */
bool moGetWindowContentSize(const std::string &title, int &width, int &height);

/* Show (regular app) or hide (accessory, no dock icon) the process in the Dock. */
void moSetDockIcon(bool visible);

/* Number of ImageDisplay windows currently open (moImageDisplayModule.cpp). */
int moImageDisplayWindowCount();

#endif
