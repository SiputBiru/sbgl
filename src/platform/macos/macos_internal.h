#ifndef SBGL_MACOS_INTERNAL_H
#define SBGL_MACOS_INTERNAL_H

#include "core/sbgl_platform.h"
#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>

@interface SBGLMetalView : NSView
@end

struct sbgl_Window {
  __unsafe_unretained NSWindow* nativeWindow;
  __unsafe_unretained SBGLMetalView* view;
  sbgl_InputState* input;
  bool shouldClose;
  bool resized;
  bool minimized;
  bool focused;
  bool cursorVisible;
  bool cursorLocked;
  bool cursorVisibleRequested;
  bool cursorLockedRequested;
  int width;
  int height;
  double mouseRemainderX;
  double mouseRemainderY;
};

SBGL_Scancode sbgl_macos_scancode(unsigned short keyCode);
void sbgl_macos_process_event(sbgl_Window* window, NSEvent* event);

#endif
