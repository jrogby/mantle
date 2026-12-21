/*
 * Real content size of a native window, looked up by title.
 *
 * OpenCV's Cocoa backend reports the image size from getWindowImageRect(),
 * not the window size, so ImageDisplay asks AppKit directly.
 */

#import <Cocoa/Cocoa.h>
#include "WindowSize.h"

namespace mantle {

void setDockIcon(bool visible) {
  @autoreleasepool {
    if(NSApp == nil) {
      if(visible) return;  // highgui creates the app with its first window
      [NSApplication sharedApplication];
    }
    [NSApp setActivationPolicy:(visible ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyAccessory)];
  }
}

bool getWindowContentSize(const std::string &title, int &width, int &height, double *backing) {
  @autoreleasepool {
    if(NSApp == nil) return false;
    NSString *t = [NSString stringWithUTF8String:title.c_str()];
    for(NSWindow *w in [NSApp windows]) {
      if(![[w title] isEqualToString:t]) continue;
      NSRect r = [[w contentView] frame];
      width = (int)r.size.width;
      height = (int)r.size.height;
      if(backing) *backing = [w backingScaleFactor];
      return width > 0 && height > 0;
    }
  }
  return false;
}

bool getScreenContentSize(int &width, int &height) {
  @autoreleasepool {
    NSScreen *sc = [NSScreen mainScreen];
    if(sc == nil) return false;
    // usable area (no menu bar / Dock) minus a window title bar
    NSRect r = [NSWindow contentRectForFrameRect:[sc visibleFrame] styleMask:NSWindowStyleMaskTitled];
    width = (int)r.size.width;
    height = (int)r.size.height;
    return width > 0 && height > 0;
  }
}

}  // namespace mantle
