// <windows.h>: Wine's, plus what the game uses that Wine 9's headers lack or declare differently.
#pragma once
#include_next <windows.h>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#ifdef __cplusplus
// In Microsoft's headers MONITORINFOEXA derives from MONITORINFO in C++; in Wine's it only starts with its fields.
inline BOOL GetMonitorInfoA(HMONITOR monitor, MONITORINFOEXA* info) {
    return GetMonitorInfoA(monitor, (LPMONITORINFO)info);
}
#endif

// Not Windows': keys a scripted run holds, asked by GetAsyncKeyState before the keyboard (linux/winshim/user.cpp).
#ifdef __cplusplus
void PiratesSetAsyncKeyStateHook(SHORT (*hook)(int key));
#endif
