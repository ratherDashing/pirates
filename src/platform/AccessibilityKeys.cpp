#include "platform/AccessibilityKeys.h"

#include <string.h>

AccessibilityKeys::AccessibilityKeys() {
#ifdef PIRATES_LINUX
    // Mouse Keys and Sticky Keys are the desktop's own business here: nothing is turned off or restored.
    memset(&mouseKeys, 0, sizeof(mouseKeys));
    memset(&stickyKeys, 0, sizeof(stickyKeys));
#else
    memset(&mouseKeys, 0, sizeof(mouseKeys));
    mouseKeys.cbSize = sizeof(mouseKeys);
    if (SystemParametersInfoA(SPI_GETMOUSEKEYS, sizeof(mouseKeys), &mouseKeys, 0)) {
        MOUSEKEYS off;
        memset(&off, 0, sizeof(off));
        off.cbSize = sizeof(off);
        SystemParametersInfoA(SPI_SETMOUSEKEYS, sizeof(off), &off, SPIF_SENDCHANGE);
    }
    memset(&stickyKeys, 0, sizeof(stickyKeys));
    stickyKeys.cbSize = sizeof(stickyKeys);
    if (SystemParametersInfoA(SPI_GETSTICKYKEYS, sizeof(stickyKeys), &stickyKeys, 0)) {
        STICKYKEYS off;
        off.dwFlags = 0;
        off.cbSize = sizeof(off);
        SystemParametersInfoA(SPI_SETSTICKYKEYS, sizeof(off), &off, SPIF_SENDCHANGE);
    }
#endif
}
