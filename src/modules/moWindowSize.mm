/*
 * Real content size of a native window, looked up by title.
 *
 * OpenCV's Cocoa backend reports the image size from getWindowImageRect(),
 * not the window size, so ImageDisplay asks AppKit directly.
 */

#import <Cocoa/Cocoa.h>
#include "moWindowSize.h"

bool moGetWindowContentSize(const std::string &title, int &width, int &height) {
	@autoreleasepool {
		if ( NSApp == nil )
			return false;
		NSString *t = [NSString stringWithUTF8String:title.c_str()];
		for ( NSWindow *w in [NSApp windows] ) {
			if ( ![[w title] isEqualToString:t] )
				continue;
			NSRect r = [[w contentView] frame];
			width = (int) r.size.width;
			height = (int) r.size.height;
			return width > 0 && height > 0;
		}
	}
	return false;
}
