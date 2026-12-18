#pragma once

// Key codes match GLFW's values so the GLFW platform can pass them straight
// through and the headless test harness can synthesize the same numbers.
enum Key {
    KEY_SPACE = 32, KEY_APOSTROPHE = 39, KEY_COMMA = 44, KEY_MINUS = 45, KEY_PERIOD = 46,
    KEY_SLASH = 47, KEY_0 = 48, KEY_1 = 49, KEY_2 = 50, KEY_3 = 51, KEY_4 = 52, KEY_5 = 53,
    KEY_6 = 54, KEY_7 = 55, KEY_8 = 56, KEY_9 = 57, KEY_SEMICOLON = 59, KEY_EQUAL = 61,
    KEY_A = 65, KEY_B = 66, KEY_C = 67, KEY_D = 68, KEY_E = 69, KEY_F = 70, KEY_G = 71,
    KEY_H = 72, KEY_I = 73, KEY_J = 74, KEY_K = 75, KEY_L = 76, KEY_M = 77, KEY_N = 78,
    KEY_O = 79, KEY_P = 80, KEY_Q = 81, KEY_R = 82, KEY_S = 83, KEY_T = 84, KEY_U = 85,
    KEY_V = 86, KEY_W = 87, KEY_X = 88, KEY_Y = 89, KEY_Z = 90,
    KEY_ESCAPE = 256, KEY_ENTER = 257, KEY_TAB = 258, KEY_BACKSPACE = 259,
    KEY_RIGHT = 262, KEY_LEFT = 263, KEY_DOWN = 264, KEY_UP = 265,
    KEY_LEFT_SHIFT = 340, KEY_LEFT_CONTROL = 341, KEY_LEFT_ALT = 342,
    KEY_RIGHT_SHIFT = 344, KEY_RIGHT_CONTROL = 345, KEY_RIGHT_ALT = 346,
    KEY_F1 = 290, KEY_F2 = 291, KEY_F3 = 292, KEY_F4 = 293, KEY_F5 = 294, KEY_F6 = 295,
    KEY_F7 = 296, KEY_F8 = 297, KEY_F9 = 298, KEY_F10 = 299, KEY_F11 = 300, KEY_F12 = 301,
    KEY_COUNT = 512
};

enum MouseButton { MOUSE_LEFT = 0, MOUSE_RIGHT = 1, MOUSE_MIDDLE = 2, MOUSE_COUNT = 8 };

struct InputState {
    bool down[KEY_COUNT] = {};
    bool pressed[KEY_COUNT] = {};
    bool released[KEY_COUNT] = {};
    bool mouseDown[MOUSE_COUNT] = {};
    bool mousePressed[MOUSE_COUNT] = {};
    bool mouseReleased[MOUSE_COUNT] = {};
    float mouseX = 0.0f, mouseY = 0.0f;      // window pixels, origin top-left
    float mouseDX = 0.0f, mouseDY = 0.0f;    // raw delta while captured
    float scroll = 0.0f;

    bool keyDown(int k) const { return k >= 0 && k < KEY_COUNT && down[k]; }
    bool keyPressed(int k) const { return k >= 0 && k < KEY_COUNT && pressed[k]; }
    bool keyReleased(int k) const { return k >= 0 && k < KEY_COUNT && released[k]; }
    bool mouseHeld(int b) const { return b >= 0 && b < MOUSE_COUNT && mouseDown[b]; }
    bool mouseClicked(int b) const { return b >= 0 && b < MOUSE_COUNT && mousePressed[b]; }

    void clearTransitions() {
        for (int i = 0; i < KEY_COUNT; i++) { pressed[i] = false; released[i] = false; }
        for (int i = 0; i < MOUSE_COUNT; i++) { mousePressed[i] = false; mouseReleased[i] = false; }
        mouseDX = mouseDY = 0.0f;
        scroll = 0.0f;
    }
};
