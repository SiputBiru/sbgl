#include "macos_internal.h"
#include <string.h>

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
    case 31: return SBGL_SCANCODE_O;
    case 32: return SBGL_SCANCODE_U;
    case 34: return SBGL_SCANCODE_I;
    case 35: return SBGL_SCANCODE_P;
    case 37: return SBGL_SCANCODE_L;
    case 38: return SBGL_SCANCODE_J;
    case 40: return SBGL_SCANCODE_K;
    case 41: return SBGL_SCANCODE_SEMICOLON;
    case 45: return SBGL_SCANCODE_N;
    case 46: return SBGL_SCANCODE_M;
    case 48: return SBGL_SCANCODE_TAB;
    case 49: return SBGL_SCANCODE_SPACE;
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
    default: return SBGL_SCANCODE_UNKNOWN;
  }
}

void sbgl_macos_process_event(sbgl_Window* window, NSEvent* event) {
  if (!window || !window->input || event.window != window->nativeWindow) return;
  sbgl_InputState* input = window->input;
  if (event.type == NSEventTypeKeyDown || event.type == NSEventTypeKeyUp) {
    SBGL_Scancode code = sbgl_macos_scancode(event.keyCode);
    if (code < SBGL_SCANCODE_MAX) {
      bool down = event.type == NSEventTypeKeyDown;
      if (down && !input->keysDown[code]) input->keysPressed[code] = true;
      input->keysDown[code] = down;
    }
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
    input->mouseDeltaX += (int)event.deltaX;
    input->mouseDeltaY -= (int)event.deltaY;
  }
}
