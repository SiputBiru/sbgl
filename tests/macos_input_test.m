#include "core/sbl_arena.h"
#include "platform/macos/macos_internal.h"
#include <IOKit/hidsystem/IOLLEvent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "Input check failed at line %d: %s\n", __LINE__, #condition); \
    failed = true; \
  } \
} while (0)

@interface SBGLTestEvent : NSEvent
@property(nonatomic, assign) NSWindow* target;
@property(nonatomic) NSEventType testType;
@property(nonatomic) NSEventModifierFlags testFlags;
@property(nonatomic) unsigned short testKeyCode;
@property(nonatomic) NSPoint testLocation;
@property(nonatomic) CGFloat testDeltaX;
@property(nonatomic) CGFloat testDeltaY;
@end

@implementation SBGLTestEvent
- (NSWindow*)window { return self.target; }
- (NSEventType)type { return self.testType; }
- (NSEventModifierFlags)modifierFlags { return self.testFlags; }
- (unsigned short)keyCode { return self.testKeyCode; }
- (NSPoint)locationInWindow { return self.testLocation; }
- (CGFloat)deltaX { return self.testDeltaX; }
- (CGFloat)deltaY { return self.testDeltaY; }
@end

int main(void) {
  @autoreleasepool {
    bool failed = false;
    SblArena arena;
    if (!sbl_arena_init(&arena, 4096)) return 1;
    sbgl_InputState input = { 0 };
    sbgl_Window* window = NULL;
    if (sbgl_os_CreateWindow(&arena, &input, 400, 300, "SBgl input test", &window) !=
        SBGL_PLATFORM_SUCCESS) {
      sbl_arena_free(&arena);
      return 1;
    }

    const char* accessory = getenv("SBGL_COCOA_ACCESSORY");
    if (accessory && strcmp(accessory, "1") == 0) {
      CHECK(NSRunningApplication.currentApplication.activationPolicy == NSApplicationActivationPolicyAccessory);
    }
    CHECK(window->nativeWindow.acceptsMouseMovedEvents);
    SBGLTestEvent* event = [[SBGLTestEvent alloc] init];
    event.target = window->nativeWindow;
    event.testType = NSEventTypeFlagsChanged;
    event.testFlags = NSEventModifierFlagShift | NX_DEVICELSHIFTKEYMASK;
    sbgl_macos_process_event(window, event);
    CHECK(input.keysDown[SBGL_SCANCODE_LSHIFT]);
    CHECK(input.keysPressed[SBGL_SCANCODE_LSHIFT]);
    CHECK(!input.keysDown[SBGL_SCANCODE_RSHIFT]);

    memset(input.keysPressed, 0, sizeof(input.keysPressed));
    event.testFlags |= NX_DEVICERSHIFTKEYMASK;
    sbgl_macos_process_event(window, event);
    CHECK(input.keysDown[SBGL_SCANCODE_LSHIFT] && input.keysDown[SBGL_SCANCODE_RSHIFT]);
    CHECK(!input.keysPressed[SBGL_SCANCODE_LSHIFT] && input.keysPressed[SBGL_SCANCODE_RSHIFT]);

    event.testFlags = NSEventModifierFlagShift | NX_DEVICERSHIFTKEYMASK;
    sbgl_macos_process_event(window, event);
    CHECK(!input.keysDown[SBGL_SCANCODE_LSHIFT] && input.keysDown[SBGL_SCANCODE_RSHIFT]);
    event.testFlags = 0;
    sbgl_macos_process_event(window, event);
    CHECK(!input.keysDown[SBGL_SCANCODE_RSHIFT]);

    event.testType = NSEventTypeKeyDown;
    event.testKeyCode = 255;
    sbgl_macos_process_event(window, event);
    CHECK(!input.keysDown[SBGL_SCANCODE_UNKNOWN]);
    event.testKeyCode = 0;
    sbgl_macos_process_event(window, event);
    CHECK(input.keysDown[SBGL_SCANCODE_A] && input.keysPressed[SBGL_SCANCODE_A]);
    input.keysPressed[SBGL_SCANCODE_A] = false;
    sbgl_macos_process_event(window, event);
    CHECK(!input.keysPressed[SBGL_SCANCODE_A]);
    event.testType = NSEventTypeKeyUp;
    sbgl_macos_process_event(window, event);
    CHECK(!input.keysDown[SBGL_SCANCODE_A]);

    event.testType = NSEventTypeFlagsChanged;
    event.testFlags = NSEventModifierFlagControl | NSEventModifierFlagOption |
                      NX_DEVICELCTLKEYMASK | NX_DEVICERCTLKEYMASK |
                      NX_DEVICELALTKEYMASK | NX_DEVICERALTKEYMASK;
    sbgl_macos_process_event(window, event);
    CHECK(input.keysDown[SBGL_SCANCODE_LCTRL] && input.keysDown[SBGL_SCANCODE_RCTRL]);
    CHECK(input.keysDown[SBGL_SCANCODE_LALT] && input.keysDown[SBGL_SCANCODE_RALT]);

    event.testType = NSEventTypeMouseMoved;
    event.testLocation = NSMakePoint(30, 40);
    event.testDeltaX = 2;
    event.testDeltaY = -3;
    sbgl_macos_process_event(window, event);
    NSPoint pixels = [window->view convertPointToBacking:event.testLocation];
    CGFloat scale = window->nativeWindow.backingScaleFactor;
    CHECK(input.mouseX == (int)pixels.x && input.mouseY == window->height - (int)pixels.y);
    CHECK(input.mouseDeltaX == (int)(2 * scale) && input.mouseDeltaY == (int)(-3 * scale));
    input.mouseDeltaX = 0;
    input.mouseDeltaY = 0;
    event.testType = NSEventTypeLeftMouseDragged;
    event.testDeltaX = 0.25 / scale;
    event.testDeltaY = 0.25 / scale;
    for (int i = 0; i < 4; ++i) sbgl_macos_process_event(window, event);
    CHECK(input.mouseDeltaX == 1 && input.mouseDeltaY == 1);

    input.mouseDown[SBGL_MOUSE_BUTTON_LEFT] = true;
    sbgl_os_SetCursorVisible(window, false);
    [window->nativeWindow.delegate windowDidResignKey:
      [NSNotification notificationWithName:NSWindowDidResignKeyNotification object:window->nativeWindow]];
    CHECK(!input.keysDown[SBGL_SCANCODE_LCTRL] && !input.keysDown[SBGL_SCANCODE_RALT]);
    CHECK(!input.keysPressed[SBGL_SCANCODE_LCTRL] && !input.mouseDown[SBGL_MOUSE_BUTTON_LEFT]);
    CHECK(input.mouseDeltaX == 0 && input.mouseDeltaY == 0 && window->cursorVisible);
    [window->nativeWindow.delegate windowDidBecomeKey:
      [NSNotification notificationWithName:NSWindowDidBecomeKeyNotification object:window->nativeWindow]];
    CHECK(!window->cursorVisible);
    sbgl_os_SetCursorVisible(window, true);

    sbgl_os_DestroyWindow(window);
    sbl_arena_free(&arena);
    return failed ? 1 : 0;
  }
}
