// The Microsoft C runtime's own names (the underscore functions and a few that glibc lacks). Implemented in
// linux/winshim/crt.cpp where glibc has no equivalent to map to.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define stricmp strcasecmp
#define strnicmp strncasecmp
#define _strdup strdup
#define strcmpi strcasecmp
#define _strcmpi strcasecmp
#define _stat stat
#define _fstat fstat
#define _vsnprintf vsnprintf
#define _snprintf snprintf
#define _isnan isnan
#define _finite isfinite
#define _MAX_PATH 260
#define _MAX_DRIVE 3
#define _MAX_DIR 256
#define _MAX_FNAME 256
#define _MAX_EXT 256

char* _strupr(char* text);
char* _strlwr(char* text);
char* _itoa(int value, char* buffer, int radix);
char* _ltoa(int value, char* buffer, int radix);
char* _i64toa(long long value, char* buffer, int radix);
long long _atoi64(const char* text);
void _splitpath(const char* path, char* drive, char* dir, char* fname, char* ext);
void _makepath(char* path, const char* drive, const char* dir, const char* fname, const char* ext);
size_t _msize(void* block);
void* _aligned_malloc(size_t size, size_t alignment);
void _aligned_free(void* block);
unsigned int _control87(unsigned int value, unsigned int mask);
unsigned int _controlfp(unsigned int value, unsigned int mask);
unsigned int _clearfp(void);
unsigned int _rotl(unsigned int value, int shift);
unsigned int _rotr(unsigned int value, int shift);

// Files by Windows path: backslashes, any letter case, drive-relative to the game's folder.
// -> the path as it is on disk (in a static per-thread buffer), or the lower-cased guess when nothing matches.
const char* PiratesUnixPath(const char* windowsPath);
FILE* PiratesFopen(const char* path, const char* mode);
#define fopen PiratesFopen

#ifdef __cplusplus
}
#endif
