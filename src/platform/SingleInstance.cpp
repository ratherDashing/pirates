#include "platform/SingleInstance.h"

bool CheckSingleInstance(const char* mutexName, const char* windowClass, const char* windowName, HANDLE* mutex) {
    if (mutexName != NULL && *mutexName != '\0') {
        *mutex = CreateMutexA(NULL, FALSE, mutexName);
        if (*mutex != NULL) {
            if (GetLastError() != ERROR_ALREADY_EXISTS) {
                return true;
            }
#ifndef PIRATES_LINUX
            // (On Linux the other copy's window is not ours to find and raise.)
            if (windowClass != NULL && *windowClass != '\0' && windowName != NULL && *windowName != '\0') {
                HWND window = FindWindowA(windowClass, windowName);
                if (window != NULL) {
                    if (IsIconic(window)) {
                        ShowWindow(window, SW_RESTORE);
                    }
                    SetForegroundWindow(window);
                }
            }
#endif
        }
    }
    return false;
}
