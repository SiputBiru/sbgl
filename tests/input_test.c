#include <stdio.h>
#include "test_check.h"
#include <string.h>
#include "../include/sbgl_input.h"

static void test_input_state_layout(void) {
    sbgl_InputState state;
    memset(&state, 0, sizeof(state));

    printf("InputState Size: %zu bytes\n", sizeof(sbgl_InputState));
    
    // Check scancode bounds
    TEST_CHECK(SBGL_SCANCODE_MAX == 512);
    TEST_CHECK(sizeof(state.keysDown) == 512 * sizeof(bool));
    TEST_CHECK(sizeof(state.keysPressed) == 512 * sizeof(bool));
    
    // Check mouse button bounds
    TEST_CHECK(SBGL_MOUSE_BUTTON_MAX == 8);
    TEST_CHECK(sizeof(state.mouseDown) == 8 * sizeof(bool));
    
    // Verify that the internal mouse tracking is present
    state._internalMouseX = 10;
    state._internalMouseY = 20;
    TEST_CHECK(state._internalMouseX == 10);
    TEST_CHECK(state._internalMouseY == 20);
}

static void test_scancodes(void) {
    // Verify some key scancodes against USB HID expectations.
    TEST_CHECK(SBGL_SCANCODE_UNKNOWN == 0);
    TEST_CHECK(SBGL_SCANCODE_A == 4);
    TEST_CHECK(SBGL_SCANCODE_B == 5);
    TEST_CHECK(SBGL_SCANCODE_C == 6);
    TEST_CHECK(SBGL_SCANCODE_D == 7);
    TEST_CHECK(SBGL_SCANCODE_E == 8);
    TEST_CHECK(SBGL_SCANCODE_F == 9);
    TEST_CHECK(SBGL_SCANCODE_G == 10);
    TEST_CHECK(SBGL_SCANCODE_H == 11);
    TEST_CHECK(SBGL_SCANCODE_I == 12);
    TEST_CHECK(SBGL_SCANCODE_J == 13);
    TEST_CHECK(SBGL_SCANCODE_K == 14);
    TEST_CHECK(SBGL_SCANCODE_L == 15);
    TEST_CHECK(SBGL_SCANCODE_M == 16);
    TEST_CHECK(SBGL_SCANCODE_N == 17);
    TEST_CHECK(SBGL_SCANCODE_O == 18);
    TEST_CHECK(SBGL_SCANCODE_P == 19);
    TEST_CHECK(SBGL_SCANCODE_Q == 20);
    TEST_CHECK(SBGL_SCANCODE_R == 21);
    TEST_CHECK(SBGL_SCANCODE_S == 22);
    TEST_CHECK(SBGL_SCANCODE_T == 23);
    TEST_CHECK(SBGL_SCANCODE_U == 24);
    TEST_CHECK(SBGL_SCANCODE_V == 25);
    TEST_CHECK(SBGL_SCANCODE_W == 26);
    TEST_CHECK(SBGL_SCANCODE_X == 27);
    TEST_CHECK(SBGL_SCANCODE_Y == 28);
    TEST_CHECK(SBGL_SCANCODE_Z == 29);
    
    TEST_CHECK(SBGL_SCANCODE_1 == 30);
    TEST_CHECK(SBGL_SCANCODE_0 == 39);

    TEST_CHECK(SBGL_SCANCODE_RETURN == 40);
    TEST_CHECK(SBGL_SCANCODE_ESCAPE == 41);
    TEST_CHECK(SBGL_SCANCODE_BACKSPACE == 42);
    TEST_CHECK(SBGL_SCANCODE_TAB == 43);
    TEST_CHECK(SBGL_SCANCODE_SPACE == 44);

    TEST_CHECK(SBGL_SCANCODE_RIGHT == 79);
    TEST_CHECK(SBGL_SCANCODE_LEFT == 80);
    TEST_CHECK(SBGL_SCANCODE_DOWN == 81);
    TEST_CHECK(SBGL_SCANCODE_UP == 82);

    TEST_CHECK(SBGL_SCANCODE_LSHIFT == 225);
    TEST_CHECK(SBGL_SCANCODE_LCTRL == 224);
    TEST_CHECK(SBGL_SCANCODE_LALT == 226);
}

static void test_mouse_buttons(void) {
    TEST_CHECK(SBGL_MOUSE_BUTTON_LEFT == 0);
    TEST_CHECK(SBGL_MOUSE_BUTTON_RIGHT == 1);
    TEST_CHECK(SBGL_MOUSE_BUTTON_MIDDLE == 2);
}

static void test_mouse_modes(void) {
    TEST_CHECK(SBGL_MOUSE_MODE_NORMAL == 0);
    TEST_CHECK(SBGL_MOUSE_MODE_HIDDEN == 1);
    TEST_CHECK(SBGL_MOUSE_MODE_CAPTURED == 2);
}

int main(void) {
    printf("--- SBgl Input Test ---\n");
    test_input_state_layout();
    test_scancodes();
    test_mouse_buttons();
    test_mouse_modes();
    printf("All input tests passed!\n");
    return 0;
}
