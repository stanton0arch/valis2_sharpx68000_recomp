/*
 * Host keyboard to X68000 keyboard scan codes: letters by the host layout,
 * the other keys by position.
 *
 * One exception: the arrow keys give the numeric keypad 8, 2, 4 and 6. The
 * game reads its directions from the numeric keypad (or the joystick), never
 * from the X68000 cursor keys, and many host keyboards have no keypad.
 *
 * X68000 keys without a host counterpart at the same place: CLR is Num Lock,
 * HELP the menu key, BREAK Pause and COPY Print Screen. Tab, F11 and F12 are
 * kept by the program (fast forward, fullscreen, screenshots).
 */
#include "frontend/keymap.h"

/* X68000 scan codes of the letters A to Z. */
static const unsigned char letters[26] = {0x1E, 0x2E, 0x2C, 0x20, 0x13, 0x21, 0x22, 0x23, 0x18,
                                          0x24, 0x25, 0x26, 0x30, 0x2F, 0x19, 0x1A, 0x11, 0x14,
                                          0x1F, 0x15, 0x17, 0x2D, 0x12, 0x2B, 0x16, 0x2A};

unsigned v2_keymap_key(SDL_Scancode scancode, SDL_Keycode key)
{
    if (key >= SDLK_A && key <= SDLK_Z) {
        return letters[key - SDLK_A];
    }
    if (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z && key != SDLK_UNKNOWN) {
        return 0; /* AZERTY: the comma key, where QWERTY has M */
    }
    return v2_keymap_scancode(scancode);
}

unsigned v2_keymap_scancode(SDL_Scancode scancode)
{
    if (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z) {
        return letters[scancode - SDL_SCANCODE_A];
    }
    if (scancode >= SDL_SCANCODE_1 && scancode <= SDL_SCANCODE_0) {
        return 0x02u + (unsigned)(scancode - SDL_SCANCODE_1); /* 1-9, then 0 */
    }
    if (scancode >= SDL_SCANCODE_F1 && scancode <= SDL_SCANCODE_F10) {
        return 0x63u + (unsigned)(scancode - SDL_SCANCODE_F1);
    }
    switch (scancode) {
    case SDL_SCANCODE_ESCAPE:
        return 0x01;
    case SDL_SCANCODE_MINUS:
        return 0x0C;
    case SDL_SCANCODE_EQUALS:
        return 0x0D;
    case SDL_SCANCODE_BACKSPACE:
        return 0x0F;
    case SDL_SCANCODE_TAB:
        return 0x10;
    case SDL_SCANCODE_LEFTBRACKET:
        return 0x1B;
    case SDL_SCANCODE_RIGHTBRACKET:
        return 0x1C;
    case SDL_SCANCODE_RETURN:
        return 0x1D;
    case SDL_SCANCODE_SEMICOLON:
        return 0x27;
    case SDL_SCANCODE_APOSTROPHE:
        return 0x28;
    case SDL_SCANCODE_BACKSLASH:
        return 0x29;
    case SDL_SCANCODE_COMMA:
        return 0x31;
    case SDL_SCANCODE_PERIOD:
        return 0x32;
    case SDL_SCANCODE_SLASH:
        return 0x33;
    case SDL_SCANCODE_SPACE:
        return 0x35;
    case SDL_SCANCODE_HOME:
        return 0x36;
    case SDL_SCANCODE_DELETE:
        return 0x37;
    case SDL_SCANCODE_PAGEUP:
        return 0x38;
    case SDL_SCANCODE_PAGEDOWN:
        return 0x39;
    case SDL_SCANCODE_END:
        return 0x3A; /* UNDO */
    case SDL_SCANCODE_LEFT:
        return 0x47; /* keypad 4 */
    case SDL_SCANCODE_UP:
        return 0x44; /* keypad 8 */
    case SDL_SCANCODE_RIGHT:
        return 0x49; /* keypad 6 */
    case SDL_SCANCODE_DOWN:
        return 0x4C; /* keypad 2 */
    case SDL_SCANCODE_KP_DIVIDE:
        return 0x40;
    case SDL_SCANCODE_KP_MULTIPLY:
        return 0x41;
    case SDL_SCANCODE_KP_MINUS:
        return 0x42;
    case SDL_SCANCODE_KP_7:
        return 0x43;
    case SDL_SCANCODE_KP_8:
        return 0x44;
    case SDL_SCANCODE_KP_9:
        return 0x45;
    case SDL_SCANCODE_KP_PLUS:
        return 0x46;
    case SDL_SCANCODE_KP_4:
        return 0x47;
    case SDL_SCANCODE_KP_5:
        return 0x48;
    case SDL_SCANCODE_KP_6:
        return 0x49;
    case SDL_SCANCODE_KP_EQUALS:
        return 0x4A;
    case SDL_SCANCODE_KP_1:
        return 0x4B;
    case SDL_SCANCODE_KP_2:
        return 0x4C;
    case SDL_SCANCODE_KP_3:
        return 0x4D;
    case SDL_SCANCODE_KP_ENTER:
        return 0x4E;
    case SDL_SCANCODE_KP_0:
        return 0x4F;
    case SDL_SCANCODE_KP_PERIOD:
        return 0x51;
    case SDL_SCANCODE_INSERT:
        return 0x5E;
    case SDL_SCANCODE_NONUSBACKSLASH:
    case SDL_SCANCODE_INTERNATIONAL1:
        return 0x34; /* _ (right of the slash key on Japanese keyboards) */
    case SDL_SCANCODE_INTERNATIONAL3:
        return 0x0E; /* yen */
    case SDL_SCANCODE_NUMLOCKCLEAR:
        return 0x3F; /* CLR */
    case SDL_SCANCODE_APPLICATION:
        return 0x54; /* HELP (VAL1: 15/31 kHz display switch) */
    case SDL_SCANCODE_CAPSLOCK:
        return 0x5D; /* CAPS */
    case SDL_SCANCODE_PAUSE:
        return 0x61; /* BREAK */
    case SDL_SCANCODE_PRINTSCREEN:
        return 0x62; /* COPY */
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
        return 0x70;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
        return 0x71;
    case SDL_SCANCODE_LALT:
        return 0x72; /* OPT.1 */
    case SDL_SCANCODE_RALT:
        return 0x73; /* OPT.2 */
    default:
        return 0;
    }
}
