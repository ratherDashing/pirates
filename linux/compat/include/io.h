// <io.h> of the Microsoft C runtime, as far as the engine and the game use it (linux/winshim/crt.cpp).
#pragma once
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __cplusplus
extern "C" {
#endif
#define _O_RDONLY O_RDONLY
#define _O_WRONLY O_WRONLY
#define _O_RDWR O_RDWR
#define _O_CREAT O_CREAT
#define _O_TRUNC O_TRUNC
#define _O_APPEND O_APPEND
#define _O_BINARY 0
#define _O_TEXT 0
#define O_BINARY 0
#define _S_IREAD S_IRUSR
#define _S_IWRITE S_IWUSR
#define _A_SUBDIR 0x10
struct _finddata_t {
    unsigned attrib;
    long long time_create, time_access, time_write;
    unsigned size;
    char name[260];
};
intptr_t _findfirst(const char* pattern, struct _finddata_t* data);
int _findnext(intptr_t handle, struct _finddata_t* data);
int _findclose(intptr_t handle);
int PiratesOpen(const char* path, int flags, ...);
int _access(const char* path, int mode);
#define _open PiratesOpen
#define _close close
#define _read read
#define _write write
#define _lseek lseek
#define _unlink unlink
#ifdef __cplusplus
}
#endif
