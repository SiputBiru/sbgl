#include "macos_internal.h"
#include "core/sbl_arena.h"
#include <mach/mach_time.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <stdlib.h>
#include <string.h>

@implementation SBGLMetalView
- (CALayer*)makeBackingLayer {
  return [CAMetalLayer layer];
}

- (BOOL)wantsUpdateLayer {
  return YES;
}

- (void)updateLayer {
  CAMetalLayer* metalLayer = (CAMetalLayer*)self.layer;
  metalLayer.device = MTLCreateSystemDefaultDevice();
  metalLayer.pixelFormat = MTLPixelFormatBGRA8Unorm;
  metalLayer.framebufferOnly = YES;
  metalLayer.contentsScale = self.window.backingScaleFactor;
}

- (BOOL)acceptsFirstResponder {
  return YES;
}

- (void)keyDown:(NSEvent*)event {
  /* PollEvents already records mapped keys. Consume them here so AppKit's
     default responder does not alert for an unhandled game control. */
  if (!(event.modifierFlags & NSEventModifierFlagCommand) &&
      sbgl_macos_scancode(event.keyCode) != SBGL_SCANCODE_UNKNOWN)
    return;
  [super keyDown:event];
}
@end

static void update_drawable_size(sbgl_Window* window);
static void update_cursor_state(sbgl_Window* window);

@interface SBGLWindowDelegate : NSObject <NSWindowDelegate>
@property(nonatomic, assign) sbgl_Window* state;
@end

@implementation SBGLWindowDelegate
- (BOOL)windowShouldClose:(NSWindow*)sender {
  (void)sender;
  self.state->shouldClose = true;
  return NO;
}
- (void)windowDidResize:(NSNotification*)notification {
  (void)notification;
  update_drawable_size(self.state);
}
- (void)windowDidMiniaturize:(NSNotification*)notification {
  (void)notification;
  self.state->minimized = true;
  self.state->resized = true;
}
- (void)windowDidDeminiaturize:(NSNotification*)notification {
  (void)notification;
  self.state->minimized = false;
  update_drawable_size(self.state);
  self.state->resized = true;
}
- (void)windowDidBecomeKey:(NSNotification*)notification {
  (void)notification;
  self.state->focused = true;
  update_cursor_state(self.state);
}
- (void)windowDidResignKey:(NSNotification*)notification {
  (void)notification;
  self.state->focused = false;
  memset(self.state->input->keysDown, 0, sizeof(self.state->input->keysDown));
  memset(self.state->input->keysPressed, 0, sizeof(self.state->input->keysPressed));
  memset(self.state->input->mouseDown, 0, sizeof(self.state->input->mouseDown));
  self.state->input->mouseDeltaX = 0;
  self.state->input->mouseDeltaY = 0;
  self.state->mouseRemainderX = 0;
  self.state->mouseRemainderY = 0;
  update_cursor_state(self.state);
}
@end

static char sbgl_window_delegate_key;
static char sbgl_window_state_key;

static void update_drawable_size(sbgl_Window* window) {
  if (!window || !window->view) return;
  NSSize points = window->view.bounds.size;
  NSSize pixels = [window->view convertSizeToBacking:points];
  int width = (int)pixels.width;
  int height = (int)pixels.height;
  CAMetalLayer* layer = (CAMetalLayer*)window->view.layer;
  layer.contentsScale = window->nativeWindow.backingScaleFactor;
  layer.drawableSize = CGSizeMake(width, height);
  if (width != window->width || height != window->height) {
    window->width = width;
    window->height = height;
    window->resized = true;
  }
}

sbgl_platform_Result sbgl_os_CreateWindow(
  struct SblArena* arena,
  sbgl_InputState* input,
  int width,
  int height,
  const char* title,
  sbgl_Window** outWindow
) {
  if (!arena || !input || !title || !outWindow) return SBGL_PLATFORM_ERROR_INIT_FAILED;
  *outWindow = NULL;

  @autoreleasepool {
    [NSApplication sharedApplication];
    const char* accessory = getenv("SBGL_COCOA_ACCESSORY");
    [NSApp setActivationPolicy:accessory && strcmp(accessory, "1") == 0
      ? NSApplicationActivationPolicyAccessory
      : NSApplicationActivationPolicyRegular];

    sbgl_Window* window = SBL_ARENA_PUSH_STRUCT_ZERO(arena, sbgl_Window);
    if (!window) return SBGL_PLATFORM_ERROR_INIT_FAILED;
    window->input = input;
    window->focused = true;
    window->cursorVisible = true;
    window->cursorVisibleRequested = true;

    NSString* nsTitle = [[NSString alloc] initWithBytes:title
                                                 length:strlen(title)
                                               encoding:NSUTF8StringEncoding];
    if (!nsTitle) return SBGL_PLATFORM_ERROR_INIT_FAILED;
    NSRect frame = NSMakeRect(100, 100, width, height);
    NSUInteger style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                       NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
    NSWindow* nativeWindow = [[NSWindow alloc] initWithContentRect:frame
                                                         styleMask:style
                                                           backing:NSBackingStoreBuffered
                                                             defer:NO];
    if (!nativeWindow) return SBGL_PLATFORM_ERROR_INIT_FAILED;
    CFRetain((__bridge CFTypeRef)nativeWindow);
    window->nativeWindow = nativeWindow;
    window->nativeWindow.title = nsTitle;
    window->nativeWindow.releasedWhenClosed = NO;
    window->nativeWindow.acceptsMouseMovedEvents = YES;
    SBGLMetalView* view = [[SBGLMetalView alloc] initWithFrame:NSMakeRect(0, 0, width, height)];
    window->view = view;
    window->view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    window->view.wantsLayer = YES;
    CAMetalLayer* metalLayer = (CAMetalLayer*)window->view.layer;
    metalLayer.device = MTLCreateSystemDefaultDevice();
    metalLayer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    metalLayer.framebufferOnly = YES;
    window->nativeWindow.contentView = window->view;
    [window->nativeWindow makeFirstResponder:window->view];
    SBGLWindowDelegate* delegate = [[SBGLWindowDelegate alloc] init];
    delegate.state = window;
    window->nativeWindow.delegate = delegate;
    objc_setAssociatedObject(window->nativeWindow, &sbgl_window_delegate_key,
                             delegate, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(window->nativeWindow, &sbgl_window_state_key,
                             (__bridge id)window, OBJC_ASSOCIATION_ASSIGN);

    [window->nativeWindow makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    update_drawable_size(window);
    *outWindow = window;
  }
  return SBGL_PLATFORM_SUCCESS;
}

void sbgl_os_DestroyWindow(sbgl_Window* window) {
  if (!window) return;
  @autoreleasepool {
    NSWindow* nativeWindow = window->nativeWindow;
    window->focused = false;
    update_cursor_state(window);
    nativeWindow.delegate = nil;
    [nativeWindow close];
    window->nativeWindow = nil;
    window->view = nil;
    CFRelease((__bridge CFTypeRef)nativeWindow);
  }
}

bool sbgl_os_WindowShouldClose(sbgl_Window* window) {
  return !window || window->shouldClose;
}

void sbgl_os_GetWindowSize(sbgl_Window* window, int* width, int* height) {
  if (width) *width = window && !window->minimized ? window->width : 0;
  if (height) *height = window && !window->minimized ? window->height : 0;
}

bool sbgl_os_WasWindowResized(sbgl_Window* window) {
  if (!window) return false;
  bool resized = window->resized;
  window->resized = false;
  return resized;
}

static void update_cursor_state(sbgl_Window* window) {
  bool locked = window->focused && window->cursorLockedRequested;
  bool visible = !window->focused || window->cursorVisibleRequested;
  if (window->cursorLocked != locked) {
    if (CGAssociateMouseAndMouseCursorPosition(!locked) == kCGErrorSuccess) {
      window->cursorLocked = locked;
    }
  }
  if (window->cursorVisible != visible) {
    window->cursorVisible = visible;
    if (visible) [NSCursor unhide];
    else [NSCursor hide];
  }
}

void sbgl_os_SetCursorVisible(sbgl_Window* window, bool visible) {
  if (!window) return;
  window->cursorVisibleRequested = visible;
  update_cursor_state(window);
}

void sbgl_os_SetCursorLocked(sbgl_Window* window, bool locked) {
  if (!window) return;
  window->cursorLockedRequested = locked;
  update_cursor_state(window);
}

bool sbgl_os_IsWindowFocused(sbgl_Window* window) {
  return window && window->focused;
}

void sbgl_os_PollEvents(sbgl_Window* window) {
  if (!window) return;
  @autoreleasepool {
    window->input->mouseDeltaX = 0;
    window->input->mouseDeltaY = 0;
    NSEvent* event;
    NSDate* deadline = window->minimized && !window->shouldClose
      ? [NSDate dateWithTimeIntervalSinceNow:0.016]
      : [NSDate distantPast];
    while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                       untilDate:deadline
                                          inMode:NSDefaultRunLoopMode
                                         dequeue:YES])) {
      deadline = [NSDate distantPast];
      if (event.type == NSEventTypeApplicationDefined) continue;
      if (event.type == NSEventTypeKeyDown || event.type == NSEventTypeKeyUp ||
          event.type == NSEventTypeFlagsChanged ||
          event.type == NSEventTypeLeftMouseDown || event.type == NSEventTypeLeftMouseUp ||
          event.type == NSEventTypeRightMouseDown || event.type == NSEventTypeRightMouseUp ||
          event.type == NSEventTypeOtherMouseDown || event.type == NSEventTypeOtherMouseUp ||
          event.type == NSEventTypeMouseMoved || event.type == NSEventTypeLeftMouseDragged ||
          event.type == NSEventTypeRightMouseDragged || event.type == NSEventTypeOtherMouseDragged) {
        sbgl_Window* eventWindow = event.window
          ? (__bridge sbgl_Window*)objc_getAssociatedObject(event.window, &sbgl_window_state_key)
          : NULL;
        sbgl_macos_process_event(eventWindow, event);
      }
      [NSApp sendEvent:event];
    }
    [NSApp updateWindows];
    update_drawable_size(window);
  }
}

uint64_t sbgl_os_GetPerfCount(sbgl_Window* window) {
  (void)window;
  return mach_absolute_time();
}

uint64_t sbgl_os_GetPerfFreq(sbgl_Window* window) {
  (void)window;
  mach_timebase_info_data_t info;
  mach_timebase_info(&info);
  return (uint64_t)((1000000000.0 * (double)info.denom) / (double)info.numer);
}

void* sbgl_os_GetNativeWindowHandle(sbgl_Window* window) {
  return window ? (__bridge void*)window->view.layer : NULL;
}

void* sbgl_os_GetNativeInstanceHandle(sbgl_Window* window) {
  (void)window;
  return NULL;
}

void* sbgl_os_GetNativeDisplayHandle(sbgl_Window* window) {
  (void)window;
  return NULL;
}
