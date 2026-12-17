#include "macos_internal.h"
#include <IOKit/hidsystem/IOLLEvent.h>

SBGL_Scancode sbgl_macos_scancode(unsigned short keyCode) {
  switch (keyCode) {
    case 0: return SBGL_SCANCODE_A;
    case 1: return SBGL_SCANCODE_S;
    case 2: return SBGL_SCANCODE_D;
    case 3: return SBGL_SCANCODE_F;
    case 4: return SBGL_SCANCODE_H;
    case 5: return SBGL_SCANCODE_G;
    case 6: return SBGL_SCANCODE_Z;
    case 7: return SBGL_SCANCODE_X;
    case 8: return SBGL_SCANCODE_C;
    case 9: return SBGL_SCANCODE_V;
    case 11: return SBGL_SCANCODE_B;
    case 12: return SBGL_SCANCODE_Q;
    case 13: return SBGL_SCANCODE_W;
    case 14: return SBGL_SCANCODE_E;
    case 15: return SBGL_SCANCODE_R;
    case 16: return SBGL_SCANCODE_Y;
    case 17: return SBGL_SCANCODE_T;
    case 18: return SBGL_SCANCODE_1;
    case 19: return SBGL_SCANCODE_2;
    case 20: return SBGL_SCANCODE_3;
    case 21: return SBGL_SCANCODE_4;
    case 22: return SBGL_SCANCODE_6;
    case 23: return SBGL_SCANCODE_5;
    case 24: return SBGL_SCANCODE_EQUAL;
    case 25: return SBGL_SCANCODE_9;
    case 26: return SBGL_SCANCODE_7;
    case 27: return SBGL_SCANCODE_MINUS;
    case 28: return SBGL_SCANCODE_8;
    case 29: return SBGL_SCANCODE_0;
    case 30: return SBGL_SCANCODE_RIGHTBRACKET;
    case 31: return SBGL_SCANCODE_O;
    case 32: return SBGL_SCANCODE_U;
    case 33: return SBGL_SCANCODE_LEFTBRACKET;
    case 34: return SBGL_SCANCODE_I;
    case 35: return SBGL_SCANCODE_P;
    case 37: return SBGL_SCANCODE_L;
    case 38: return SBGL_SCANCODE_J;
    case 39: return SBGL_SCANCODE_APOSTROPHE;
    case 40: return SBGL_SCANCODE_K;
    case 41: return SBGL_SCANCODE_SEMICOLON;
    case 42: return SBGL_SCANCODE_BACKSLASH;
    case 43: return SBGL_SCANCODE_COMMA;
    case 44: return SBGL_SCANCODE_SLASH;
    case 45: return SBGL_SCANCODE_N;
    case 46: return SBGL_SCANCODE_M;
    case 47: return SBGL_SCANCODE_PERIOD;
    case 48: return SBGL_SCANCODE_TAB;
    case 49: return SBGL_SCANCODE_SPACE;
    case 50: return SBGL_SCANCODE_GRAVE;
    case 51: return SBGL_SCANCODE_BACKSPACE;
    case 53: return SBGL_SCANCODE_ESCAPE;
    case 123: return SBGL_SCANCODE_LEFT;
    case 124: return SBGL_SCANCODE_RIGHT;
    case 125: return SBGL_SCANCODE_DOWN;
    case 126: return SBGL_SCANCODE_UP;
    case 56: return SBGL_SCANCODE_LSHIFT;
    case 60: return SBGL_SCANCODE_RSHIFT;
    case 59: return SBGL_SCANCODE_LCTRL;
    case 62: return SBGL_SCANCODE_RCTRL;
    case 58: return SBGL_SCANCODE_LALT;
    case 61: return SBGL_SCANCODE_RALT;
    case 36: return SBGL_SCANCODE_RETURN;
    case 122: return SBGL_SCANCODE_F1;
    case 120: return SBGL_SCANCODE_F2;
    case 99: return SBGL_SCANCODE_F3;
    case 118: return SBGL_SCANCODE_F4;
    case 96: return SBGL_SCANCODE_F5;
    case 97: return SBGL_SCANCODE_F6;
    case 98: return SBGL_SCANCODE_F7;
    case 100: return SBGL_SCANCODE_F8;
    case 101: return SBGL_SCANCODE_F9;
    case 109: return SBGL_SCANCODE_F10;
    case 103: return SBGL_SCANCODE_F11;
    case 111: return SBGL_SCANCODE_F12;
    case 114: return SBGL_SCANCODE_INSERT;
    case 115: return SBGL_SCANCODE_HOME;
    case 116: return SBGL_SCANCODE_PAGEUP;
    case 117: return SBGL_SCANCODE_DELETE;
    case 119: return SBGL_SCANCODE_END;
    case 121: return SBGL_SCANCODE_PAGEDOWN;
    case 65: return SBGL_SCANCODE_KP_PERIOD;
    case 67: return SBGL_SCANCODE_KP_MULTIPLY;
    case 69: return SBGL_SCANCODE_KP_PLUS;
    case 71: return SBGL_SCANCODE_NUMLOCKCLEAR;
    case 75: return SBGL_SCANCODE_KP_DIVIDE;
    case 76: return SBGL_SCANCODE_KP_ENTER;
    case 78: return SBGL_SCANCODE_KP_MINUS;
    case 82: return SBGL_SCANCODE_KP_0;
    case 83: return SBGL_SCANCODE_KP_1;
    case 84: return SBGL_SCANCODE_KP_2;
    case 85: return SBGL_SCANCODE_KP_3;
    case 86: return SBGL_SCANCODE_KP_4;
    case 87: return SBGL_SCANCODE_KP_5;
    case 88: return SBGL_SCANCODE_KP_6;
    case 89: return SBGL_SCANCODE_KP_7;
    case 91: return SBGL_SCANCODE_KP_8;
    case 92: return SBGL_SCANCODE_KP_9;
    default: return SBGL_SCANCODE_UNKNOWN;
  }
}

static void update_modifier(sbgl_InputState* input, SBGL_Scancode code, bool down) {
  if (down && !input->keysDown[code]) input->keysPressed[code] = true;
  input->keysDown[code] = down;
}

void sbgl_macos_process_event(sbgl_Window* window, NSEvent* event) {
  if (!window || !window->input || event.window != window->nativeWindow) return;
  sbgl_InputState* input = window->input;
  if (event.type == NSEventTypeKeyDown || event.type == NSEventTypeKeyUp) {
    SBGL_Scancode code = sbgl_macos_scancode(event.keyCode);
    if (code != SBGL_SCANCODE_UNKNOWN && code < SBGL_SCANCODE_MAX) {
      bool down = event.type == NSEventTypeKeyDown;
      if (down && !input->keysDown[code]) input->keysPressed[code] = true;
      input->keysDown[code] = down;
    }
  } else if (event.type == NSEventTypeFlagsChanged) {
    NSUInteger flags = event.modifierFlags;
    update_modifier(input, SBGL_SCANCODE_LSHIFT, (flags & NX_DEVICELSHIFTKEYMASK) != 0);
    update_modifier(input, SBGL_SCANCODE_RSHIFT, (flags & NX_DEVICERSHIFTKEYMASK) != 0);
    update_modifier(input, SBGL_SCANCODE_LCTRL, (flags & NX_DEVICELCTLKEYMASK) != 0);
    update_modifier(input, SBGL_SCANCODE_RCTRL, (flags & NX_DEVICERCTLKEYMASK) != 0);
    update_modifier(input, SBGL_SCANCODE_LALT, (flags & NX_DEVICELALTKEYMASK) != 0);
    update_modifier(input, SBGL_SCANCODE_RALT, (flags & NX_DEVICERALTKEYMASK) != 0);
    update_modifier(input, SBGL_SCANCODE_CAPSLOCK, (flags & NSEventModifierFlagCapsLock) != 0);
  } else if (event.type == NSEventTypeLeftMouseDown || event.type == NSEventTypeLeftMouseUp) {
    input->mouseDown[SBGL_MOUSE_BUTTON_LEFT] = event.type == NSEventTypeLeftMouseDown;
  } else if (event.type == NSEventTypeRightMouseDown || event.type == NSEventTypeRightMouseUp) {
    input->mouseDown[SBGL_MOUSE_BUTTON_RIGHT] = event.type == NSEventTypeRightMouseDown;
  } else if (event.type == NSEventTypeOtherMouseDown || event.type == NSEventTypeOtherMouseUp) {
    if (event.buttonNumber == 2) input->mouseDown[SBGL_MOUSE_BUTTON_MIDDLE] = event.type == NSEventTypeOtherMouseDown;
  } else if (event.type == NSEventTypeMouseMoved || event.type == NSEventTypeLeftMouseDragged ||
             event.type == NSEventTypeRightMouseDragged || event.type == NSEventTypeOtherMouseDragged) {
    NSPoint point = [window->view convertPoint:event.locationInWindow fromView:nil];
    point = [window->view convertPointToBacking:point];
    input->mouseX = (int)point.x;
    input->mouseY = window->height - (int)point.y;
    double scale = window->nativeWindow.backingScaleFactor;
    window->mouseRemainderX += event.deltaX * scale;
    window->mouseRemainderY += event.deltaY * scale;
    int deltaX = (int)window->mouseRemainderX;
    int deltaY = (int)window->mouseRemainderY;
    window->mouseRemainderX -= deltaX;
    window->mouseRemainderY -= deltaY;
    input->mouseDeltaX += deltaX;
    input->mouseDeltaY += deltaY;
  }
}
