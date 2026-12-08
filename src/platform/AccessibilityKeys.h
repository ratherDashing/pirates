#ifndef PLATFORM_ACCESSIBILITYKEYS_H
#define PLATFORM_ACCESSIBILITYKEYS_H

#include <windows.h>

// The user's mouse-keys and sticky-keys settings, saved while the game runs with both turned off.
struct AccessibilityKeys {
    MOUSEKEYS mouseKeys;
    STICKYKEYS stickyKeys;

    AccessibilityKeys();
    ~AccessibilityKeys() {
#ifndef PIRATES_LINUX
        if (mouseKeys.cbSize != 0) {
            SystemParametersInfoA(SPI_SETMOUSEKEYS, sizeof(mouseKeys), &mouseKeys, SPIF_SENDCHANGE);
        }
        if (stickyKeys.cbSize != 0) {
            SystemParametersInfoA(SPI_SETSTICKYKEYS, sizeof(stickyKeys), &stickyKeys, SPIF_SENDCHANGE);
        }
#endif
    }
};

#endif
