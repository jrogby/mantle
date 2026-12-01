#ifndef MO_WINDOW_SIZE_H
#define MO_WINDOW_SIZE_H

#include <string>

/* Content size (points) of the native window with this title; false if not found. */
bool moGetWindowContentSize(const std::string &title, int &width, int &height);

#endif
