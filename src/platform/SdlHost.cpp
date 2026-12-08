// The Linux build's window, events, keys, mouse cursor and monitors, on SDL3 (platform/SdlHost.h).
#ifdef PIRATES_LINUX

#include "platform/SdlHost.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <string.h>

#include <deque>
#include <mutex>

static SDL_Window* s_window;
static SDL_Window* s_hiddenWindow;  // "destroyed", waiting for SdlShutdown
static bool s_bBordered;
static bool s_bFullscreenDesktop;  // the window covers its monitor: SDL's desktop full screen
static bool s_bQuitPosted;
static int s_quitCode;
static DWORD s_messageTime;

// Messages made of SDL's events, and the program's own (SdlPostMessage, from any thread).
static std::mutex s_queueLock;
static std::deque<MSG> s_queue;

static SHORT (*s_keyHook)(int virtualKey);

bool g_bSteamKeyboard = true;
// SdlBeginTextEntry calls not yet ended.
static int s_textEntryDepth;

static void Post(UINT message, WPARAM wParam, LPARAM lParam) {
    MSG msg = {};
    msg.hwnd = (HWND)s_window;
    msg.message = message;
    msg.wParam = wParam;
    msg.lParam = lParam;
    msg.time = GetTickCount();
    std::lock_guard<std::mutex> lock(s_queueLock);
    s_queue.push_back(msg);
}

// ---- Keys

struct KeyName {
    SDL_Scancode scancode;
    BYTE vk;
    BYTE scan;  // the PC keyboard's make code, as WM_KEYDOWN's lParam carries it
    bool extended;
};

static const KeyName s_keys[] = {
    {SDL_SCANCODE_ESCAPE, VK_ESCAPE, 0x01, false}, {SDL_SCANCODE_1, '1', 0x02, false},
    {SDL_SCANCODE_2, '2', 0x03, false}, {SDL_SCANCODE_3, '3', 0x04, false}, {SDL_SCANCODE_4, '4', 0x05, false},
    {SDL_SCANCODE_5, '5', 0x06, false}, {SDL_SCANCODE_6, '6', 0x07, false}, {SDL_SCANCODE_7, '7', 0x08, false},
    {SDL_SCANCODE_8, '8', 0x09, false}, {SDL_SCANCODE_9, '9', 0x0a, false}, {SDL_SCANCODE_0, '0', 0x0b, false},
    {SDL_SCANCODE_MINUS, VK_OEM_MINUS, 0x0c, false}, {SDL_SCANCODE_EQUALS, VK_OEM_PLUS, 0x0d, false},
    {SDL_SCANCODE_BACKSPACE, VK_BACK, 0x0e, false}, {SDL_SCANCODE_TAB, VK_TAB, 0x0f, false},
    {SDL_SCANCODE_Q, 'Q', 0x10, false}, {SDL_SCANCODE_W, 'W', 0x11, false}, {SDL_SCANCODE_E, 'E', 0x12, false},
    {SDL_SCANCODE_R, 'R', 0x13, false}, {SDL_SCANCODE_T, 'T', 0x14, false}, {SDL_SCANCODE_Y, 'Y', 0x15, false},
    {SDL_SCANCODE_U, 'U', 0x16, false}, {SDL_SCANCODE_I, 'I', 0x17, false}, {SDL_SCANCODE_O, 'O', 0x18, false},
    {SDL_SCANCODE_P, 'P', 0x19, false}, {SDL_SCANCODE_LEFTBRACKET, VK_OEM_4, 0x1a, false},
    {SDL_SCANCODE_RIGHTBRACKET, VK_OEM_6, 0x1b, false}, {SDL_SCANCODE_RETURN, VK_RETURN, 0x1c, false},
    {SDL_SCANCODE_LCTRL, VK_CONTROL, 0x1d, false}, {SDL_SCANCODE_A, 'A', 0x1e, false},
    {SDL_SCANCODE_S, 'S', 0x1f, false}, {SDL_SCANCODE_D, 'D', 0x20, false}, {SDL_SCANCODE_F, 'F', 0x21, false},
    {SDL_SCANCODE_G, 'G', 0x22, false}, {SDL_SCANCODE_H, 'H', 0x23, false}, {SDL_SCANCODE_J, 'J', 0x24, false},
    {SDL_SCANCODE_K, 'K', 0x25, false}, {SDL_SCANCODE_L, 'L', 0x26, false},
    {SDL_SCANCODE_SEMICOLON, VK_OEM_1, 0x27, false}, {SDL_SCANCODE_APOSTROPHE, VK_OEM_7, 0x28, false},
    {SDL_SCANCODE_GRAVE, VK_OEM_3, 0x29, false}, {SDL_SCANCODE_LSHIFT, VK_SHIFT, 0x2a, false},
    {SDL_SCANCODE_BACKSLASH, VK_OEM_5, 0x2b, false}, {SDL_SCANCODE_Z, 'Z', 0x2c, false},
    {SDL_SCANCODE_X, 'X', 0x2d, false}, {SDL_SCANCODE_C, 'C', 0x2e, false}, {SDL_SCANCODE_V, 'V', 0x2f, false},
    {SDL_SCANCODE_B, 'B', 0x30, false}, {SDL_SCANCODE_N, 'N', 0x31, false}, {SDL_SCANCODE_M, 'M', 0x32, false},
    {SDL_SCANCODE_COMMA, VK_OEM_COMMA, 0x33, false}, {SDL_SCANCODE_PERIOD, VK_OEM_PERIOD, 0x34, false},
    {SDL_SCANCODE_SLASH, VK_OEM_2, 0x35, false}, {SDL_SCANCODE_RSHIFT, VK_SHIFT, 0x36, false},
    {SDL_SCANCODE_KP_MULTIPLY, VK_MULTIPLY, 0x37, false}, {SDL_SCANCODE_LALT, VK_MENU, 0x38, false},
    {SDL_SCANCODE_SPACE, VK_SPACE, 0x39, false}, {SDL_SCANCODE_CAPSLOCK, VK_CAPITAL, 0x3a, false},
    {SDL_SCANCODE_F1, VK_F1, 0x3b, false}, {SDL_SCANCODE_F2, VK_F2, 0x3c, false},
    {SDL_SCANCODE_F3, VK_F3, 0x3d, false}, {SDL_SCANCODE_F4, VK_F4, 0x3e, false},
    {SDL_SCANCODE_F5, VK_F5, 0x3f, false}, {SDL_SCANCODE_F6, VK_F6, 0x40, false},
    {SDL_SCANCODE_F7, VK_F7, 0x41, false}, {SDL_SCANCODE_F8, VK_F8, 0x42, false},
    {SDL_SCANCODE_F9, VK_F9, 0x43, false}, {SDL_SCANCODE_F10, VK_F10, 0x44, false},
    {SDL_SCANCODE_NUMLOCKCLEAR, VK_NUMLOCK, 0x45, true}, {SDL_SCANCODE_SCROLLLOCK, VK_SCROLL, 0x46, false},
    // The number pad is the game's main control: its keys are always the digits, whatever Num Lock says.
    {SDL_SCANCODE_KP_7, VK_NUMPAD7, 0x47, false}, {SDL_SCANCODE_KP_8, VK_NUMPAD8, 0x48, false},
    {SDL_SCANCODE_KP_9, VK_NUMPAD9, 0x49, false}, {SDL_SCANCODE_KP_MINUS, VK_SUBTRACT, 0x4a, false},
    {SDL_SCANCODE_KP_4, VK_NUMPAD4, 0x4b, false}, {SDL_SCANCODE_KP_5, VK_NUMPAD5, 0x4c, false},
    {SDL_SCANCODE_KP_6, VK_NUMPAD6, 0x4d, false}, {SDL_SCANCODE_KP_PLUS, VK_ADD, 0x4e, false},
    {SDL_SCANCODE_KP_1, VK_NUMPAD1, 0x4f, false}, {SDL_SCANCODE_KP_2, VK_NUMPAD2, 0x50, false},
    {SDL_SCANCODE_KP_3, VK_NUMPAD3, 0x51, false}, {SDL_SCANCODE_KP_0, VK_NUMPAD0, 0x52, false},
    {SDL_SCANCODE_KP_PERIOD, VK_DECIMAL, 0x53, false}, {SDL_SCANCODE_NONUSBACKSLASH, VK_OEM_102, 0x56, false},
    {SDL_SCANCODE_F11, VK_F11, 0x57, false}, {SDL_SCANCODE_F12, VK_F12, 0x58, false},
    {SDL_SCANCODE_KP_ENTER, VK_RETURN, 0x1c, true}, {SDL_SCANCODE_RCTRL, VK_CONTROL, 0x1d, true},
    {SDL_SCANCODE_KP_DIVIDE, VK_DIVIDE, 0x35, true}, {SDL_SCANCODE_PRINTSCREEN, VK_SNAPSHOT, 0x37, true},
    {SDL_SCANCODE_RALT, VK_MENU, 0x38, true}, {SDL_SCANCODE_PAUSE, VK_PAUSE, 0x45, false},
    {SDL_SCANCODE_HOME, VK_HOME, 0x47, true}, {SDL_SCANCODE_UP, VK_UP, 0x48, true},
    {SDL_SCANCODE_PAGEUP, VK_PRIOR, 0x49, true}, {SDL_SCANCODE_LEFT, VK_LEFT, 0x4b, true},
    {SDL_SCANCODE_RIGHT, VK_RIGHT, 0x4d, true}, {SDL_SCANCODE_END, VK_END, 0x4f, true},
    {SDL_SCANCODE_DOWN, VK_DOWN, 0x50, true}, {SDL_SCANCODE_PAGEDOWN, VK_NEXT, 0x51, true},
    {SDL_SCANCODE_INSERT, VK_INSERT, 0x52, true}, {SDL_SCANCODE_DELETE, VK_DELETE, 0x53, true},
    {SDL_SCANCODE_LGUI, VK_LWIN, 0x5b, true}, {SDL_SCANCODE_RGUI, VK_RWIN, 0x5c, true},
    {SDL_SCANCODE_APPLICATION, VK_APPS, 0x5d, true},
};

static const KeyName* KeyOfScancode(SDL_Scancode scancode) {
    for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); ++i) {
        if (s_keys[i].scancode == scancode) {
            return &s_keys[i];
        }
    }
    return NULL;
}

static bool ScancodeDown(SDL_Scancode scancode) {
    int count = 0;
    const bool* state = SDL_GetKeyboardState(&count);
    return state != NULL && (int)scancode < count && state[scancode];
}

static bool VirtualKeyDown(int vk) {
    switch (vk) {
    case VK_LBUTTON:
        return (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) != 0;
    case VK_RBUTTON:
        return (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_RMASK) != 0;
    case VK_MBUTTON:
        return (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_MMASK) != 0;
    case VK_LSHIFT:
        return ScancodeDown(SDL_SCANCODE_LSHIFT);
    case VK_RSHIFT:
        return ScancodeDown(SDL_SCANCODE_RSHIFT);
    case VK_LCONTROL:
        return ScancodeDown(SDL_SCANCODE_LCTRL);
    case VK_RCONTROL:
        return ScancodeDown(SDL_SCANCODE_RCTRL);
    case VK_LMENU:
        return ScancodeDown(SDL_SCANCODE_LALT);
    case VK_RMENU:
        return ScancodeDown(SDL_SCANCODE_RALT);
    default:
        break;
    }
    for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); ++i) {
        if (s_keys[i].vk == vk && ScancodeDown(s_keys[i].scancode)) {
            return true;
        }
    }
    return false;
}

void SdlSetKeyHook(SHORT (*hook)(int virtualKey)) {
    s_keyHook = hook;
}

SHORT SdlKeyState(int virtualKey) {
    if (s_keyHook != NULL) {
        SHORT held = s_keyHook(virtualKey);
        if (held != 0) {
            return held;
        }
    }
    // Keys count only while the game's window has the keyboard, as its own checks expect of a focused game.
    if (s_window == NULL || (SDL_GetWindowFlags(s_window) & SDL_WINDOW_INPUT_FOCUS) == 0) {
        return 0;
    }
    // Num Lock is never "held": the number pad is always digits here (see s_keys).
    if (virtualKey == VK_NUMLOCK) {
        return 0;
    }
    return VirtualKeyDown(virtualKey) ? (SHORT)0x8000 : 0;
}

SHORT SdlKeyToggle(int virtualKey) {
    if (virtualKey == VK_NUMLOCK) {
        return 1;
    }
    if (virtualKey == VK_CAPITAL) {
        return (SDL_GetModState() & SDL_KMOD_CAPS) != 0 ? 1 : 0;
    }
    return SdlKeyState(virtualKey);
}

UINT SdlMapVirtualKey(UINT code, UINT type) {
    switch (type) {
    case MAPVK_VK_TO_VSC:
        for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); ++i) {
            if (s_keys[i].vk == code) {
                return s_keys[i].scan;
            }
        }
        return 0;
    case MAPVK_VSC_TO_VK:
        for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); ++i) {
            if (s_keys[i].scan == code && !s_keys[i].extended) {
                return s_keys[i].vk;
            }
        }
        return 0;
    case MAPVK_VK_TO_CHAR:
        if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9') || code == VK_SPACE) {
            return code;
        }
        if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9) {
            return '0' + (code - VK_NUMPAD0);
        }
        switch (code) {
        case VK_OEM_MINUS: return '-';
        case VK_OEM_PLUS: return '=';
        case VK_OEM_COMMA: return ',';
        case VK_OEM_PERIOD: return '.';
        case VK_OEM_1: return ';';
        case VK_OEM_2: return '/';
        case VK_OEM_3: return '`';
        case VK_OEM_4: return '[';
        case VK_OEM_5: return '\\';
        case VK_OEM_6: return ']';
        case VK_OEM_7: return '\'';
        case VK_MULTIPLY: return '*';
        case VK_ADD: return '+';
        case VK_SUBTRACT: return '-';
        case VK_DECIMAL: return '.';
        case VK_DIVIDE: return '/';
        default: return 0;
        }
    default:
        return 0;
    }
}

// The key (low byte) and shift state (high byte: 1 = Shift) that types a character, on a US layout.
SHORT SdlVkKeyScan(char character) {
    unsigned char c = (unsigned char)character;
    if (c >= 'a' && c <= 'z') {
        return (SHORT)(c - 'a' + 'A');
    }
    if (c >= 'A' && c <= 'Z') {
        return (SHORT)(0x100 | c);
    }
    if ((c >= '0' && c <= '9') || c == ' ') {
        return (SHORT)c;
    }
    static const struct {
        char character;
        SHORT key;
    } s_symbols[] = {
        {'-', VK_OEM_MINUS}, {'=', VK_OEM_PLUS}, {',', VK_OEM_COMMA}, {'.', VK_OEM_PERIOD}, {';', VK_OEM_1},
        {'/', VK_OEM_2}, {'`', VK_OEM_3}, {'[', VK_OEM_4}, {'\\', VK_OEM_5}, {']', VK_OEM_6}, {'\'', VK_OEM_7},
        {'_', 0x100 | VK_OEM_MINUS}, {'+', 0x100 | VK_OEM_PLUS}, {'<', 0x100 | VK_OEM_COMMA},
        {'>', 0x100 | VK_OEM_PERIOD}, {':', 0x100 | VK_OEM_1}, {'?', 0x100 | VK_OEM_2}, {'~', 0x100 | VK_OEM_3},
        {'{', 0x100 | VK_OEM_4}, {'|', 0x100 | VK_OEM_5}, {'}', 0x100 | VK_OEM_6}, {'"', 0x100 | VK_OEM_7},
        {'!', 0x100 | '1'}, {'@', 0x100 | '2'}, {'#', 0x100 | '3'}, {'$', 0x100 | '4'}, {'%', 0x100 | '5'},
        {'^', 0x100 | '6'}, {'&', 0x100 | '7'}, {'*', 0x100 | '8'}, {'(', 0x100 | '9'}, {')', 0x100 | '0'},
        {'\r', VK_RETURN}, {'\t', VK_TAB}, {'\b', VK_BACK}, {27, VK_ESCAPE},
    };
    for (size_t i = 0; i < sizeof(s_symbols) / sizeof(s_symbols[0]); ++i) {
        if (s_symbols[i].character == character) {
            return s_symbols[i].key;
        }
    }
    return -1;
}

// ---- Events

static WPARAM MouseKeyFlags() {
    SDL_MouseButtonFlags buttons = SDL_GetMouseState(NULL, NULL);
    SDL_Keymod modifiers = SDL_GetModState();
    WPARAM flags = 0;
    if ((buttons & SDL_BUTTON_LMASK) != 0) {
        flags |= MK_LBUTTON;
    }
    if ((buttons & SDL_BUTTON_RMASK) != 0) {
        flags |= MK_RBUTTON;
    }
    if ((buttons & SDL_BUTTON_MMASK) != 0) {
        flags |= MK_MBUTTON;
    }
    if ((modifiers & SDL_KMOD_SHIFT) != 0) {
        flags |= MK_SHIFT;
    }
    if ((modifiers & SDL_KMOD_CTRL) != 0) {
        flags |= MK_CONTROL;
    }
    return flags;
}

// Window coordinates (points) -> client pixels, which is what the game's back buffer is measured in.
static LPARAM MousePoint(float x, float y) {
    int width = 0, height = 0, pixelWidth = 0, pixelHeight = 0;
    SDL_GetWindowSize(s_window, &width, &height);
    SDL_GetWindowSizeInPixels(s_window, &pixelWidth, &pixelHeight);
    if (width > 0 && height > 0) {
        x = x * (float)pixelWidth / (float)width;
        y = y * (float)pixelHeight / (float)height;
    }
    return MAKELPARAM((WORD)(short)x, (WORD)(short)y);
}

static void PostSize() {
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(s_window, &width, &height);
    SDL_WindowFlags flags = SDL_GetWindowFlags(s_window);
    WPARAM kind = (flags & SDL_WINDOW_MINIMIZED) != 0 ? SIZE_MINIMIZED
                  : (flags & SDL_WINDOW_MAXIMIZED) != 0 ? SIZE_MAXIMIZED : SIZE_RESTORED;
    Post(WM_SIZE, kind, MAKELPARAM(width, height));
}

// The printable character a key press types (0: none) while SDL's text input is off (SdlHost.h, "Typed text"): the
// key's in the keyboard's layout with the modifiers held, as far as one key gives one Latin-1 character. The number
// pad's digits with Num Lock on only, as text input gives them and as Windows does.
static WPARAM TypedCharacter(const SDL_KeyboardEvent* key) {
    if ((key->mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) != 0) {
        return 0;
    }
    switch (key->scancode) {
    case SDL_SCANCODE_KP_DIVIDE: return '/';
    case SDL_SCANCODE_KP_MULTIPLY: return '*';
    case SDL_SCANCODE_KP_MINUS: return '-';
    case SDL_SCANCODE_KP_PLUS: return '+';
    case SDL_SCANCODE_KP_ENTER: return 0;
    default:
        break;
    }
    if (key->scancode >= SDL_SCANCODE_KP_1 && key->scancode <= SDL_SCANCODE_KP_PERIOD) {
        if ((key->mod & SDL_KMOD_NUM) == 0) {
            return 0;
        }
        return key->scancode == SDL_SCANCODE_KP_PERIOD ? '.'
               : key->scancode == SDL_SCANCODE_KP_0 ? '0' : '1' + (key->scancode - SDL_SCANCODE_KP_1);
    }
    SDL_Keycode code = SDL_GetKeyFromScancode(key->scancode, key->mod, false);
    if (code >= 32 && code < 256 && code != SDLK_DELETE) {
        return (WPARAM)code;
    }
    return 0;
}

// Turns one SDL event into the game's messages (none, one or two), at the end of the queue.
static void Translate(const SDL_Event* event) {
    switch (event->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        Post(WM_CLOSE, 0, 0);
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        Post(WM_ACTIVATEAPP, TRUE, 0);
        Post(WM_ACTIVATE, WA_ACTIVE, 0);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        Post(WM_ACTIVATE, WA_INACTIVE, 0);
        Post(WM_ACTIVATEAPP, FALSE, 0);
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
        PostSize();
        break;
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        Post(WM_DISPLAYCHANGE, 32, 0);
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        const KeyName* key = KeyOfScancode(event->key.scancode);
        if (key == NULL) {
            break;
        }
        bool down = event->type == SDL_EVENT_KEY_DOWN;
        bool alt = (event->key.mod & SDL_KMOD_ALT) != 0 || key->vk == VK_MENU;
        LPARAM lParam = 1 | ((LPARAM)key->scan << 16) | (key->extended ? 1 << 24 : 0) | (alt ? 1 << 29 : 0);
        if (down) {
            lParam |= event->key.repeat ? 1 << 30 : 0;
        } else {
            lParam |= (1 << 30) | (1u << 31);
        }
        bool system = alt && (event->key.mod & SDL_KMOD_CTRL) == 0;
        // F10 alone is a system key on Windows too; the game expects it as one.
        if (key->vk == VK_F10) {
            system = true;
        }
        Post(down ? (system ? WM_SYSKEYDOWN : WM_KEYDOWN) : (system ? WM_SYSKEYUP : WM_KEYUP), key->vk, lParam);
        if (down && !system) {
            // The characters that Windows' TranslateMessage makes of keys that type no text.
            bool control = (event->key.mod & SDL_KMOD_CTRL) != 0;
            WPARAM character = 0;
            switch (key->vk) {
            case VK_RETURN: character = '\r'; break;
            case VK_BACK: character = '\b'; break;
            case VK_ESCAPE: character = 27; break;
            case VK_TAB: character = '\t'; break;
            default:
                if (control && key->vk >= 'A' && key->vk <= 'Z') {
                    character = key->vk - 'A' + 1;
                }
                break;
            }
            if (character == 0 && !control && !SDL_TextInputActive(s_window)) {
                character = TypedCharacter(&event->key);
            }
            if (character != 0) {
                Post(WM_CHAR, character, lParam);
            }
        }
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        // UTF-8 -> the game's 8-bit characters (Windows-1252: Latin-1 is the part that matters).
        for (const unsigned char* c = (const unsigned char*)event->text.text; *c != 0;) {
            unsigned code = *c++;
            if (code >= 0xc0 && code < 0xe0 && (*c & 0xc0) == 0x80) {
                code = ((code & 0x1f) << 6) | (*c++ & 0x3f);
            } else if (code >= 0xe0) {
                while ((*c & 0xc0) == 0x80) {
                    ++c;
                }
                code = '?';
            }
            if (code >= 32 && code < 256) {
                Post(WM_CHAR, code, 1);
            }
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        Post(WM_MOUSEMOVE, MouseKeyFlags(), MousePoint(event->motion.x, event->motion.y));
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        bool down = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        bool twice = down && event->button.clicks % 2 == 0;
        LPARAM point = MousePoint(event->button.x, event->button.y);
        WPARAM flags = MouseKeyFlags();
        switch (event->button.button) {
        case SDL_BUTTON_LEFT:
            Post(down ? (twice ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN) : WM_LBUTTONUP, flags, point);
            break;
        case SDL_BUTTON_RIGHT:
            Post(down ? (twice ? WM_RBUTTONDBLCLK : WM_RBUTTONDOWN) : WM_RBUTTONUP, flags, point);
            break;
        case SDL_BUTTON_MIDDLE:
            Post(down ? WM_MBUTTONDOWN : WM_MBUTTONUP, flags, point);
            break;
        case SDL_BUTTON_X1:
        case SDL_BUTTON_X2:
            Post(down ? WM_XBUTTONDOWN : WM_XBUTTONUP,
                 MAKEWPARAM(flags, event->button.button == SDL_BUTTON_X1 ? XBUTTON1 : XBUTTON2), point);
            break;
        default:
            break;
        }
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        int delta = (int)(event->wheel.y * WHEEL_DELTA);
        if (delta != 0) {
            Post(WM_MOUSEWHEEL, MAKEWPARAM(MouseKeyFlags(), (WORD)(short)delta),
                 MousePoint(event->wheel.mouse_x, event->wheel.mouse_y));
        }
        break;
    }
    default:
        break;
    }
}

// Takes what SDL has: everything but controllers coming and going, which platform/Gamepad.cpp takes for itself
// from the same queue. (The other controller events are of no use: the game reads the sticks and buttons directly.)
static void PumpEvents() {
    SDL_PumpEvents();
    SDL_Event event;
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST, (Uint32)SDL_EVENT_GAMEPAD_ADDED - 1) > 0 ||
           SDL_PeepEvents(&event, 1, SDL_GETEVENT, (Uint32)SDL_EVENT_GAMEPAD_REMOVED + 1, SDL_EVENT_LAST) > 0) {
        if (s_window != NULL) {
            Translate(&event);
        }
    }
}

bool SdlPollMessage(MSG* msg) {
    PumpEvents();
    std::lock_guard<std::mutex> lock(s_queueLock);
    if (!s_queue.empty()) {
        *msg = s_queue.front();
        s_queue.pop_front();
        s_messageTime = msg->time;
        return true;
    }
    if (s_bQuitPosted) {
        s_bQuitPosted = false;
        memset(msg, 0, sizeof(*msg));
        msg->message = WM_QUIT;
        msg->wParam = (WPARAM)s_quitCode;
        return true;
    }
    return false;
}

BOOL SdlWaitMessage() {
    for (;;) {
        PumpEvents();
        {
            std::lock_guard<std::mutex> lock(s_queueLock);
            if (!s_queue.empty() || s_bQuitPosted) {
                return TRUE;
            }
        }
        // Not SDL_WaitEvent: a posted message (SdlPostMessage) is not an SDL event and must not wait for one.
        SDL_Delay(5);
    }
}

BOOL SdlPostMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    Post(message, wParam, lParam);
    return TRUE;
}

void SdlPostQuit(int exitCode) {
    std::lock_guard<std::mutex> lock(s_queueLock);
    s_bQuitPosted = true;
    s_quitCode = exitCode;
}

LONG SdlMessageTime() {
    return (LONG)s_messageTime;
}

// ---- The window

static SDL_DisplayID DisplayOfPoint(int x, int y) {
    SDL_Point point = {x, y};
    SDL_DisplayID display = SDL_GetDisplayForPoint(&point);
    return display != 0 ? display : SDL_GetPrimaryDisplay();
}

static bool CoversDisplay(int x, int y, int width, int height) {
    SDL_Rect bounds;
    return SDL_GetDisplayBounds(DisplayOfPoint(x + width / 2, y + height / 2), &bounds) && bounds.x == x &&
           bounds.y == y && bounds.w == width && bounds.h == height;
}

void SdlPlaceWindow(int x, int y, int width, int height, bool move, bool resize) {
    if (s_window == NULL) {
        return;
    }
    int currentX = 0, currentY = 0, currentWidth = 0, currentHeight = 0;
    SDL_GetWindowPosition(s_window, &currentX, &currentY);
    SDL_GetWindowSize(s_window, &currentWidth, &currentHeight);
    if (!move) {
        x = currentX;
        y = currentY;
    }
    if (!resize) {
        width = currentWidth;
        height = currentHeight;
    }
    if (!s_bBordered && CoversDisplay(x, y, width, height)) {
        if (!s_bFullscreenDesktop) {
            SDL_SetWindowPosition(s_window, x, y);
            SDL_SetWindowFullscreenMode(s_window, NULL);
            SDL_SetWindowFullscreen(s_window, true);
            s_bFullscreenDesktop = true;
        }
        return;
    }
    if (s_bFullscreenDesktop) {
        SDL_SetWindowFullscreen(s_window, false);
        s_bFullscreenDesktop = false;
    }
    if (resize) {
        SDL_SetWindowSize(s_window, width, height);
    }
    if (move) {
        SDL_SetWindowPosition(s_window, x, y);
    }
    SDL_SyncWindow(s_window);
}

void SdlSetWindowBorder(bool bordered, bool resizable) {
    s_bBordered = bordered;
    if (s_window != NULL) {
        SDL_SetWindowBordered(s_window, bordered);
        SDL_SetWindowResizable(s_window, resizable);
    }
}

void SdlSetMinimumSize(int width, int height) {
    if (s_window != NULL) {
        SDL_SetWindowMinimumSize(s_window, width, height);
    }
}

HWND SdlCreateWindow(const char* title, const RECT* frame, bool bordered, bool resizable, bool hidden) {
    if (s_window != NULL) {
        return NULL;
    }
    // SDL_WINDOW_VULKAN: Direct3D is DXVK, which makes its Vulkan surface on this window.
    SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (!bordered) {
        flags |= SDL_WINDOW_BORDERLESS;
    }
    s_window = SDL_CreateWindow(title != NULL ? title : "", frame->right - frame->left, frame->bottom - frame->top,
                                flags);
    if (s_window == NULL) {
        fprintf(stderr, "pirates64: SDL_CreateWindow: %s\n", SDL_GetError());
        return NULL;
    }
    s_bBordered = bordered;
    s_bFullscreenDesktop = false;
    // SDL's text input starts with a text entry (SdlBeginTextEntry), not here: started here it would stay on for the
    // whole game, and where SDL asks for an on-screen keyboard (Steam's) that would come up with the window.
    s_textEntryDepth = 0;
    SdlPlaceWindow(frame->left, frame->top, frame->right - frame->left, frame->bottom - frame->top, true, true);
    if (!hidden) {
        SDL_ShowWindow(s_window);
    }
    return (HWND)s_window;
}

void SdlBeginTextEntry(const RECT* area) {
    if (s_window == NULL) {
        return;
    }
    if (area != NULL) {
        // Client pixels -> window coordinates (points).
        int width = 0, height = 0, pixelWidth = 0, pixelHeight = 0;
        SDL_GetWindowSize(s_window, &width, &height);
        SDL_GetWindowSizeInPixels(s_window, &pixelWidth, &pixelHeight);
        SDL_Rect rect = {(int)area->left, (int)area->top, (int)(area->right - area->left),
                         (int)(area->bottom - area->top)};
        if (pixelWidth > 0 && pixelHeight > 0) {
            rect.x = rect.x * width / pixelWidth;
            rect.y = rect.y * height / pixelHeight;
            rect.w = rect.w * width / pixelWidth;
            rect.h = rect.h * height / pixelHeight;
        }
        SDL_SetTextInputArea(s_window, &rect, rect.w);
    }
    if (s_textEntryDepth++ != 0) {
        return;
    }
    // Read by SDL at each SDL_StartTextInput (and SDL_StopTextInput), ahead of Steam's own hint.
    if (g_bSteamKeyboard) {
        SDL_ResetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD);
    } else {
        SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    }
    SDL_StartTextInput(s_window);
    char text[128];
    snprintf(text, sizeof(text), "text entry: on (text input %d, on-screen keyboard: support %d, shown %d)\n",
             SDL_TextInputActive(s_window), SDL_HasScreenKeyboardSupport(), SDL_ScreenKeyboardShown(s_window));
    OutputDebugStringA(text);
}

void SdlEndTextEntry() {
    if (s_textEntryDepth == 0 || --s_textEntryDepth != 0 || s_window == NULL) {
        return;
    }
    SDL_StopTextInput(s_window);
    char text[128];
    snprintf(text, sizeof(text), "text entry: off (text input %d)\n", SDL_TextInputActive(s_window));
    OutputDebugStringA(text);
}

bool SdlTextEntryActive() {
    return s_window != NULL && SDL_TextInputActive(s_window);
}

void SdlDestroyWindow() {
    if (s_window == NULL) {
        return;
    }
    if (s_textEntryDepth != 0) {
        s_textEntryDepth = 0;
        SDL_StopTextInput(s_window);
    }
    // The game gives up its window before it releases Direct3D, and DXVK's swap chain still needs the window's
    // connection to the display then.
    SDL_HideWindow(s_window);
    s_hiddenWindow = s_window;
    s_window = NULL;
    std::lock_guard<std::mutex> lock(s_queueLock);
    s_queue.clear();
}

void SdlShutdown() {
    if (s_hiddenWindow != NULL) {
        SDL_DestroyWindow(s_hiddenWindow);
        s_hiddenWindow = NULL;
    }
}

BOOL SdlShowWindow(int command) {
    if (s_window == NULL) {
        return FALSE;
    }
    switch (command) {
    case SW_HIDE:
        SDL_HideWindow(s_window);
        break;
    case SW_MINIMIZE:
    case SW_SHOWMINIMIZED:
    case SW_SHOWMINNOACTIVE:
        SDL_MinimizeWindow(s_window);
        break;
    case SW_MAXIMIZE:
        SDL_ShowWindow(s_window);
        SDL_MaximizeWindow(s_window);
        break;
    case SW_RESTORE:
        SDL_ShowWindow(s_window);
        SDL_RestoreWindow(s_window);
        break;
    default:
        SDL_ShowWindow(s_window);
        break;
    }
    return TRUE;
}

BOOL SdlIsMinimized() {
    return s_window != NULL && (SDL_GetWindowFlags(s_window) & SDL_WINDOW_MINIMIZED) != 0;
}

BOOL SdlIsMaximized() {
    return s_window != NULL && (SDL_GetWindowFlags(s_window) & SDL_WINDOW_MAXIMIZED) != 0;
}

BOOL SdlIsForeground() {
    return s_window != NULL && (SDL_GetWindowFlags(s_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

void SdlRaiseWindow() {
    if (s_window != NULL) {
        SDL_RaiseWindow(s_window);
    }
}

BOOL SdlGetClientRect(RECT* rect) {
    int width = 0, height = 0;
    if (s_window != NULL) {
        SDL_GetWindowSizeInPixels(s_window, &width, &height);
    }
    SetRect(rect, 0, 0, width, height);
    return s_window != NULL;
}

BOOL SdlGetWindowRect(RECT* rect) {
    int x = 0, y = 0, width = 0, height = 0;
    if (s_window != NULL) {
        SDL_GetWindowPosition(s_window, &x, &y);
        SDL_GetWindowSizeInPixels(s_window, &width, &height);
    }
    SetRect(rect, x, y, x + width, y + height);
    return s_window != NULL;
}

BOOL SdlClientToScreen(POINT* point) {
    int x = 0, y = 0;
    if (s_window != NULL) {
        SDL_GetWindowPosition(s_window, &x, &y);
    }
    point->x += x;
    point->y += y;
    return TRUE;
}

BOOL SdlScreenToClient(POINT* point) {
    int x = 0, y = 0;
    if (s_window != NULL) {
        SDL_GetWindowPosition(s_window, &x, &y);
    }
    point->x -= x;
    point->y -= y;
    return TRUE;
}

void SdlConfineMouse(bool confine) {
    if (s_window != NULL) {
        SDL_SetWindowMouseGrab(s_window, confine);
    }
}

int SdlMessageBox(const char* text, const char* caption, UINT type) {
    fprintf(stderr, "pirates64: %s: %s\n", caption != NULL ? caption : "", text != NULL ? text : "");
    SDL_MessageBoxFlags flags = (type & MB_ICONMASK) == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR
                                : (type & MB_ICONMASK) == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING
                                : SDL_MESSAGEBOX_INFORMATION;
    UINT kind = type & MB_TYPEMASK;
    if (kind == MB_YESNO || kind == MB_OKCANCEL) {
        SDL_MessageBoxButtonData buttons[2] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, kind == MB_YESNO ? IDYES : IDOK, kind == MB_YESNO ? "Yes" : "OK"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, kind == MB_YESNO ? IDNO : IDCANCEL,
             kind == MB_YESNO ? "No" : "Cancel"},
        };
        SDL_MessageBoxData data = {};
        data.flags = flags;
        data.window = s_window;
        data.title = caption != NULL ? caption : "";
        data.message = text != NULL ? text : "";
        data.numbuttons = 2;
        data.buttons = buttons;
        int pressed = 0;
        if (SDL_ShowMessageBox(&data, &pressed)) {
            return pressed;
        }
        return kind == MB_YESNO ? IDNO : IDCANCEL;
    }
    SDL_ShowSimpleMessageBox(flags, caption != NULL ? caption : "", text != NULL ? text : "", s_window);
    return IDOK;
}

// ---- The mouse cursor

static SDL_Cursor* s_arrowCursor;
static SDL_Cursor* s_waitCursor;
static HCURSOR s_currentCursor;
static int s_showCount;

HCURSOR SdlLoadCursor(LPCSTR id) {
    if (id == (LPCSTR)IDC_WAIT || id == (LPCSTR)IDC_APPSTARTING) {
        if (s_waitCursor == NULL) {
            s_waitCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
        }
        return (HCURSOR)s_waitCursor;
    }
    if (s_arrowCursor == NULL) {
        s_arrowCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    }
    return (HCURSOR)s_arrowCursor;
}

HCURSOR SdlSetCursor(HCURSOR cursor) {
    HCURSOR previous = s_currentCursor;
    s_currentCursor = cursor;
    if (cursor != NULL) {
        SDL_SetCursor((SDL_Cursor*)cursor);
        if (s_showCount >= 0) {
            SDL_ShowCursor();
        }
    } else {
        SDL_HideCursor();
    }
    return previous;
}

HCURSOR SdlGetCursor() {
    return s_currentCursor;
}

int SdlShowCursor(BOOL show) {
    s_showCount += show ? 1 : -1;
    if (s_showCount >= 0 && s_currentCursor != NULL) {
        SDL_ShowCursor();
    } else if (s_showCount < 0) {
        SDL_HideCursor();
    }
    return s_showCount;
}

// ---- Monitors

static void RectOf(const SDL_Rect& from, RECT* to) {
    to->left = from.x;
    to->top = from.y;
    to->right = from.x + from.w;
    to->bottom = from.y + from.h;
}

int SdlGetMonitors(HMONITOR* monitors, int capacity) {
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    if (displays == NULL) {
        return 0;
    }
    if (count > capacity) {
        count = capacity;
    }
    // Insertion sort: the primary first, then by the left edge, then by the top edge.
    SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    SDL_Rect bounds[64];
    int sorted = 0;
    for (int i = 0; i < count && sorted < 64; ++i) {
        SDL_Rect rect = {0, 0, 0, 0};
        SDL_GetDisplayBounds(displays[i], &rect);
        int at = sorted;
        while (at > 0) {
            SDL_DisplayID other = (SDL_DisplayID)(uintptr_t)monitors[at - 1];
            bool before = displays[i] == primary
                              ? other != primary
                              : other != primary && (rect.x < bounds[at - 1].x ||
                                                     (rect.x == bounds[at - 1].x && rect.y < bounds[at - 1].y));
            if (!before) {
                break;
            }
            monitors[at] = monitors[at - 1];
            bounds[at] = bounds[at - 1];
            --at;
        }
        monitors[at] = (HMONITOR)(uintptr_t)displays[i];
        bounds[at] = rect;
        ++sorted;
    }
    SDL_free(displays);
    return sorted;
}

HMONITOR SdlMonitorOfWindow() {
    SDL_DisplayID display = s_window != NULL ? SDL_GetDisplayForWindow(s_window) : 0;
    return (HMONITOR)(uintptr_t)(display != 0 ? display : SDL_GetPrimaryDisplay());
}

bool SdlGetMonitorRects(HMONITOR monitor, RECT* whole, RECT* work) {
    SDL_DisplayID display = (SDL_DisplayID)(uintptr_t)monitor;
    SDL_Rect bounds;
    if (!SDL_GetDisplayBounds(display, &bounds)) {
        return false;
    }
    if (whole != NULL) {
        RectOf(bounds, whole);
    }
    if (work != NULL) {
        SDL_Rect usable;
        RectOf(SDL_GetDisplayUsableBounds(display, &usable) ? usable : bounds, work);
    }
    return true;
}

bool SdlGetDesktopMode(HMONITOR monitor, int* width, int* height, int* refreshRate) {
    SDL_DisplayID display = monitor != NULL ? (SDL_DisplayID)(uintptr_t)monitor : SDL_GetPrimaryDisplay();
    const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(display);
    if (mode == NULL) {
        return false;
    }
    *width = mode->w;
    *height = mode->h;
    *refreshRate = (int)(mode->refresh_rate + 0.5f);
    return true;
}

#endif  // PIRATES_LINUX
