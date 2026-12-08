// Shared by the files of linux/winshim: the Win32 calls the game and the engine make, on SDL3 and POSIX.
#pragma once
#include <windows.h>

#include <string>

// A path as the game writes it (backslashes, any letter case, maybe "Z:") -> the file on disk.
std::string UnixPath(const char* windowsPath);
// A path on disk -> as the game expects one: "Z:\home\...".
std::string WindowsPath(const std::string& unixPath);
