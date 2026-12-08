#pragma once
#include <io.h>
#ifdef __cplusplus
extern "C" {
#endif
int _mkdir(const char* path);
char* _getcwd(char* buffer, int size);
int _chdir(const char* path);
#ifdef __cplusplus
}
#endif
