// What is left of user32: two helpers that have nothing to do with windows, and the engine's one message box
// (NiMessageBox), which goes to the game's own (src/platform/SdlHost).
#include "platform/SdlHost.h"
#include "winshim.h"

BOOL WINAPI SetRect(LPRECT rect, INT left, INT top, INT right, INT bottom) {
    rect->left = left;
    rect->top = top;
    rect->right = right;
    rect->bottom = bottom;
    return TRUE;
}

INT WINAPIV wsprintfA(LPSTR out, LPCSTR format, ...) {
    va_list args;
    va_start(args, format);
    int length = vsprintf(out, format, args);
    va_end(args);
    return length;
}

INT WINAPI MessageBoxA(HWND, LPCSTR text, LPCSTR caption, UINT type) {
    return SdlMessageBox(text, caption, type);
}
