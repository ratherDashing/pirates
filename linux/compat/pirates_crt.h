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

char* _strnset(char* text, int c, size_t count);
#define _TRUNCATE ((size_t)-1)
#define _MCW_PC 0x00030000
#define _PC_24 0x00020000
#define _PC_53 0x00010000
#define _PC_64 0x00000000
extern char** __argv;
extern int __argc;
int _snprintf_s(char* buffer, size_t size, size_t count, const char* format, ...);

// Wide characters are Windows' 16-bit ones here (-fshort-wchar), which glibc's wide functions do not understand:
// the ones the game uses are ours (linux/winshim/crt.cpp).
size_t PiratesWcslen(const wchar_t* text);
wchar_t* PiratesWcscpy(wchar_t* to, const wchar_t* from);
wchar_t* PiratesWcscat(wchar_t* to, const wchar_t* from);
int PiratesWcscmp(const wchar_t* a, const wchar_t* b);
int PiratesWcsncmp(const wchar_t* a, const wchar_t* b, size_t count);
int PiratesWcsicmp(const wchar_t* a, const wchar_t* b);
wchar_t* PiratesWcschr(const wchar_t* text, wchar_t c);
wchar_t* PiratesWcsrchr(const wchar_t* text, wchar_t c);
int PiratesWcscpyS(wchar_t* to, size_t size, const wchar_t* from);
int PiratesWcscatS(wchar_t* to, size_t size, const wchar_t* from);
int PiratesWtoi(const wchar_t* text);
int PiratesIswdigit(wchar_t c);
int PiratesVswprintf(wchar_t* buffer, const wchar_t* format, va_list args);
int PiratesSwprintf(wchar_t* buffer, const wchar_t* format, ...);
#define wcslen PiratesWcslen
#define wcscpy PiratesWcscpy
#define wcscat PiratesWcscat
#define wcscmp PiratesWcscmp
#define wcsncmp PiratesWcsncmp
#define _wcsicmp PiratesWcsicmp
#define wcschr PiratesWcschr
#define wcsrchr PiratesWcsrchr
#define wcscpy_s PiratesWcscpyS
#define wcscat_s PiratesWcscatS
#define _wtoi PiratesWtoi
#define iswdigit PiratesIswdigit
#define vswprintf PiratesVswprintf
#define swprintf PiratesSwprintf

// printf as Microsoft's: "%S", "%ls" and "%C" take 16-bit wide text, "%I64d" is 64-bit, and the underscore forms
// return -1 when the text does not fit.
int PiratesVsnprintf(char* buffer, size_t size, const char* format, va_list args);
int PiratesSnprintf(char* buffer, size_t size, const char* format, ...);
int PiratesVsprintf(char* buffer, const char* format, va_list args);
int PiratesSprintf(char* buffer, const char* format, ...);
int PiratesVsnprintfMs(char* buffer, size_t size, const char* format, va_list args);
int PiratesSnprintfMs(char* buffer, size_t size, const char* format, ...);
#define vsnprintf PiratesVsnprintf
#define snprintf PiratesSnprintf
#define vsprintf PiratesVsprintf
#define sprintf PiratesSprintf
#define _vsnprintf PiratesVsnprintfMs
#define _snprintf PiratesSnprintfMs

// Files by Windows path: backslashes, any letter case, drive-relative to the game's folder.
// -> the path as it is on disk (in a static per-thread buffer), or the lower-cased guess when nothing matches.
const char* PiratesUnixPath(const char* windowsPath);
FILE* PiratesFopen(const char* path, const char* mode);
#define fopen PiratesFopen

#ifdef __cplusplus
}
#endif
