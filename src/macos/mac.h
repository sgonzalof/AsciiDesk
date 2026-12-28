/* What the macOS files share */
#ifndef MAC_H
#define MAC_H
#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#include "app.h"

IOSurfaceRef canvasSurface(const Canvas *);     /* NULL if it is not one to show */
CGColorRef makeColor(int color) CF_RETURNS_RETAINED;
NSURL *iniURL(void);
#endif
