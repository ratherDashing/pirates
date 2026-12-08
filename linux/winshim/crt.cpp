// The Microsoft C runtime's own functions (linux/compat/pirates_crt.h, io.h, process.h, direct.h), and the
// translation of the game's Windows paths to the files on disk.
#include <SDL3/SDL.h>

#include <fcntl.h>
#include <io.h>
#include <limits.h>
#include <malloc.h>
#include <string>
#include <unistd.h>

#include "winshim.h"

// The C library's own, for this file: the game's calls go to the Pirates* forms below.
#undef vsnprintf
#undef snprintf
#undef vsprintf
#undef sprintf

extern std::string g_gameFolder;

char** __argv;
int __argc;

// ---- Paths
// The game names files as Windows does: backslashes, any letter case, sometimes with the drive that GetModuleFileName
// and friends give ("Z:", as Wine names the Unix root). On disk the names have one spelling: each component that does
// not exist as written is looked up without regard to case in its directory.

static bool PathExists(const std::string& path) {
    return SDL_GetPathInfo(path.c_str(), NULL);
}

struct NameSearch {
    const char* name;
    std::string* found;
};

static SDL_EnumerationResult SDLCALL MatchName(void* userdata, const char*, const char* name) {
    NameSearch* search = (NameSearch*)userdata;
    if (SDL_strcasecmp(name, search->name) != 0) {
        return SDL_ENUM_CONTINUE;
    }
    *search->found = name;
    return SDL_ENUM_SUCCESS;
}

static bool FindNameInDirectory(const std::string& directory, const char* name, std::string* found) {
    found->clear();
    NameSearch search = {name, found};
    return SDL_EnumerateDirectory(directory.empty() ? "." : directory.c_str(), MatchName, &search) && !found->empty();
}

std::string UnixPath(const char* windowsPath) {
    std::string path(windowsPath != NULL ? windowsPath : "");
    for (char& c : path) {
        if (c == '\\') {
            c = '/';
        }
    }
    if (path.size() >= 2 && path[1] == ':') {
        path.erase(0, 2);
    }
    if (path.empty() || PathExists(path)) {
        return path;
    }
    // The program itself, as GetModuleFileName names it (kernel.cpp): the game opens it for its build time. SDL
    // knows the program's folder (SDL_GetBasePath) but not its name; the system's link to it has both.
    if (path == g_gameFolder + "/pirates64.exe") {
        return "/proc/self/exe";
    }
    std::string result = path[0] == '/' ? "/" : "";
    size_t start = path[0] == '/' ? 1 : 0;
    bool lost = false;  // a component did not exist in any case: the rest is taken as written
    while (start <= path.size()) {
        size_t end = path.find('/', start);
        if (end == std::string::npos) {
            end = path.size();
        }
        std::string name = path.substr(start, end - start);
        if (!name.empty()) {
            std::string candidate = result + name;
            std::string actual;
            if (!lost && !PathExists(candidate) && name != "." && name != "..") {
                std::string directory = result.empty() ? "." : result;
                if (FindNameInDirectory(directory, name.c_str(), &actual)) {
                    candidate = result + actual;
                } else {
                    lost = true;
                }
            }
            result = candidate;
            if (end < path.size()) {
                result += '/';
            }
        }
        start = end + 1;
    }
    return result;
}

std::string WindowsPath(const std::string& unixPath) {
    std::string path = unixPath;
    if (!path.empty() && path[0] == '/') {
        path = "Z:" + path;
    }
    for (char& c : path) {
        if (c == '/') {
            c = '\\';
        }
    }
    return path;
}

extern "C" const char* PiratesUnixPath(const char* windowsPath) {
    static thread_local std::string buffers[8];
    static thread_local int next;
    std::string& buffer = buffers[next++ & 7];
    buffer = UnixPath(windowsPath);
    return buffer.c_str();
}

#undef fopen
extern "C" FILE* PiratesFopen(const char* path, const char* mode) {
    // "rt" / "wt" are Microsoft's text modes; glibc refuses the 't'.
    char unixMode[8];
    size_t length = 0;
    for (const char* c = mode; *c != '\0' && length + 1 < sizeof(unixMode); ++c) {
        if (*c != 't') {
            unixMode[length++] = *c;
        }
    }
    unixMode[length] = '\0';
    return fopen(UnixPath(path).c_str(), unixMode);
}

// _open gives the C library's descriptor, which the caller reads and writes with the C library (the map editor's
// data files); like fopen above it is not SDL's to do.
extern "C" int PiratesOpen(const char* path, int flags, ...) {
    va_list args;
    va_start(args, flags);
    int mode = (flags & O_CREAT) != 0 ? va_arg(args, int) : 0;
    va_end(args);
    return open(UnixPath(path).c_str(), flags, mode != 0 ? mode | 0644 : 0644);
}

// Whether the path is there: SDL does not tell what the user may do with it, and nothing asks.
extern "C" int _access(const char* path, int) {
    return PathExists(UnixPath(path)) ? 0 : -1;
}

extern "C" int _mkdir(const char* path) {
    return CreateDirectoryA(path, NULL) ? 0 : -1;
}

// POSIX: SDL reads the current directory but cannot change it.
extern "C" int _chdir(const char* path) {
    return chdir(UnixPath(path).c_str());
}

extern "C" char* _getcwd(char* buffer, int size) {
    DWORD length = size > 0 ? GetCurrentDirectoryA((DWORD)size, buffer) : 0;
    return length != 0 && length < (DWORD)size ? buffer : NULL;
}

// ---- Finding files

// '*' is any run of characters and '?' any one, without regard to letter case.
static bool MatchesPattern(const char* pattern, const char* name) {
    for (; *pattern != '\0'; ++pattern, ++name) {
        if (*pattern == '*') {
            for (;; ++name) {
                if (MatchesPattern(pattern + 1, name)) {
                    return true;
                }
                if (*name == '\0') {
                    return false;
                }
            }
        }
        if (*name == '\0' || (*pattern != '?' && SDL_tolower((unsigned char)*pattern) != SDL_tolower((unsigned char)*name))) {
            return false;
        }
    }
    return *name == '\0';
}

struct PatternSearch {
    const char* pattern;
    std::vector<std::string>* names;
};

static SDL_EnumerationResult SDLCALL CollectMatch(void* userdata, const char*, const char* name) {
    PatternSearch* search = (PatternSearch*)userdata;
    if (MatchesPattern(search->pattern, name)) {
        search->names->push_back(name);
    }
    return SDL_ENUM_CONTINUE;
}

// SDL lists what is in the directory; "." and "..", which Windows lists and every caller skips, are not in it.
bool FindFiles(const char* windowsPattern, std::string* directory, std::vector<std::string>* names) {
    std::string path = windowsPattern;
    for (char& c : path) {
        if (c == '\\') {
            c = '/';
        }
    }
    size_t slash = path.rfind('/');
    *directory = slash == std::string::npos ? "." : UnixPath(path.substr(0, slash + 1).c_str());
    std::string pattern = slash == std::string::npos ? path : path.substr(slash + 1);
    // "*.*" is every name on Windows, with a dot or without.
    if (pattern == "*.*") {
        pattern = "*";
    }
    names->clear();
    PatternSearch search = {pattern.c_str(), names};
    return SDL_EnumerateDirectory(directory->c_str(), CollectMatch, &search);
}

// ---- _findfirst

struct FindState {
    std::string directory;
    std::vector<std::string> names;
    size_t next;
};

static bool NextFindEntry(FindState* state, struct _finddata_t* data) {
    while (state->next < state->names.size()) {
        const std::string& name = state->names[state->next++];
        SDL_PathInfo info;
        if (!SDL_GetPathInfo((state->directory + "/" + name).c_str(), &info)) {
            continue;
        }
        data->attrib = info.type == SDL_PATHTYPE_DIRECTORY ? _A_SUBDIR : 0;
        data->time_create = SDL_NS_TO_SECONDS(info.create_time);
        data->time_access = SDL_NS_TO_SECONDS(info.access_time);
        data->time_write = SDL_NS_TO_SECONDS(info.modify_time);
        data->size = (unsigned)info.size;
        snprintf(data->name, sizeof(data->name), "%s", name.c_str());
        return true;
    }
    return false;
}

extern "C" intptr_t _findfirst(const char* pattern, struct _finddata_t* data) {
    FindState* state = new FindState;
    state->next = 0;
    if (!FindFiles(pattern, &state->directory, &state->names) || !NextFindEntry(state, data)) {
        delete state;
        return -1;
    }
    return (intptr_t)state;
}

extern "C" int _findnext(intptr_t handle, struct _finddata_t* data) {
    return NextFindEntry((FindState*)handle, data) ? 0 : -1;
}

extern "C" int _findclose(intptr_t handle) {
    delete (FindState*)handle;
    return 0;
}

// ---- Strings

extern "C" char* _strupr(char* text) {
    for (char* c = text; *c != '\0'; ++c) {
        *c = (char)toupper((unsigned char)*c);
    }
    return text;
}

extern "C" char* _strlwr(char* text) {
    for (char* c = text; *c != '\0'; ++c) {
        *c = (char)tolower((unsigned char)*c);
    }
    return text;
}

extern "C" char* _strnset(char* text, int c, size_t count) {
    for (char* at = text; *at != '\0' && count > 0; ++at, --count) {
        *at = (char)c;
    }
    return text;
}

static char* FormatInteger(unsigned long long magnitude, bool negative, char* buffer, int radix) {
    char digits[72];
    int count = 0;
    do {
        int digit = (int)(magnitude % (unsigned)radix);
        digits[count++] = (char)(digit < 10 ? '0' + digit : 'a' + digit - 10);
        magnitude /= (unsigned)radix;
    } while (magnitude != 0);
    char* out = buffer;
    if (negative) {
        *out++ = '-';
    }
    while (count > 0) {
        *out++ = digits[--count];
    }
    *out = '\0';
    return buffer;
}

extern "C" char* _itoa(int value, char* buffer, int radix) {
    if (radix == 10 && value < 0) {
        return FormatInteger((unsigned long long)(-(long long)value), true, buffer, radix);
    }
    return FormatInteger((unsigned int)value, false, buffer, radix);
}

extern "C" char* _ltoa(int value, char* buffer, int radix) {
    return _itoa(value, buffer, radix);
}

extern "C" char* _i64toa(long long value, char* buffer, int radix) {
    if (radix == 10 && value < 0) {
        return FormatInteger(0ULL - (unsigned long long)value, true, buffer, radix);
    }
    return FormatInteger((unsigned long long)value, false, buffer, radix);
}

extern "C" long long _atoi64(const char* text) {
    return strtoll(text, NULL, 10);
}

extern "C" void _splitpath(const char* path, char* drive, char* dir, char* fname, char* ext) {
    const char* start = path;
    if (path[0] != '\0' && path[1] == ':') {
        start = path + 2;
    }
    if (drive != NULL) {
        size_t length = (size_t)(start - path);
        memcpy(drive, path, length);
        drive[length] = '\0';
    }
    const char* name = start;
    for (const char* c = start; *c != '\0'; ++c) {
        if (*c == '\\' || *c == '/') {
            name = c + 1;
        }
    }
    if (dir != NULL) {
        size_t length = (size_t)(name - start);
        memcpy(dir, start, length);
        dir[length] = '\0';
    }
    const char* dot = strrchr(name, '.');
    if (dot == NULL) {
        dot = name + strlen(name);
    }
    if (fname != NULL) {
        size_t length = (size_t)(dot - name);
        memcpy(fname, name, length);
        fname[length] = '\0';
    }
    if (ext != NULL) {
        strcpy(ext, dot);
    }
}

extern "C" void _makepath(char* path, const char* drive, const char* dir, const char* fname, const char* ext) {
    path[0] = '\0';
    if (drive != NULL && drive[0] != '\0') {
        strncat(path, drive, 1);
        strcat(path, ":");
    }
    if (dir != NULL && dir[0] != '\0') {
        strcat(path, dir);
        char last = dir[strlen(dir) - 1];
        if (last != '\\' && last != '/') {
            strcat(path, "\\");
        }
    }
    if (fname != NULL) {
        strcat(path, fname);
    }
    if (ext != NULL && ext[0] != '\0') {
        if (ext[0] != '.') {
            strcat(path, ".");
        }
        strcat(path, ext);
    }
}

// ---- Memory, floating point, bits

extern "C" size_t _msize(void* block) {
    return malloc_usable_size(block);
}

extern "C" void* _aligned_malloc(size_t size, size_t alignment) {
    void* block = NULL;
    if (alignment < sizeof(void*)) {
        alignment = sizeof(void*);
    }
    return posix_memalign(&block, alignment, size) == 0 ? block : NULL;
}

extern "C" void _aligned_free(void* block) {
    free(block);
}

// SSE has no precision control: the x64 Windows runtime ignores _MCW_PC too and reports 53-bit.
extern "C" unsigned int _control87(unsigned int, unsigned int) {
    return _PC_53;
}

extern "C" unsigned int _controlfp(unsigned int, unsigned int) {
    return _PC_53;
}

extern "C" unsigned int _clearfp(void) {
    return 0;
}

extern "C" unsigned int _rotl(unsigned int value, int shift) {
    shift &= 31;
    return shift == 0 ? value : (value << shift) | (value >> (32 - shift));
}

extern "C" unsigned int _rotr(unsigned int value, int shift) {
    shift &= 31;
    return shift == 0 ? value : (value >> shift) | (value << (32 - shift));
}

// Microsoft's "secure" snprintf: always terminated, -1 when the text was cut.
extern "C" int _snprintf_s(char* buffer, size_t size, size_t count, const char* format, ...) {
    va_list args;
    va_start(args, format);
    size_t limit = count == _TRUNCATE || count >= size ? size : count + 1;
    int length = vsnprintf(buffer, limit, format, args);
    va_end(args);
    return length < 0 || (size_t)length >= limit ? -1 : length;
}

// ---- Threads

struct ThreadStart {
    unsigned (*start)(void*);
    void* argument;
};

extern "C" uintptr_t _beginthreadex(void*, unsigned stackSize, unsigned (*start)(void*), void* argument,
                                    unsigned flags, unsigned* threadId) {
    DWORD id = 0;
    HANDLE thread = CreateThread(NULL, stackSize, (LPTHREAD_START_ROUTINE)(void*)start, argument, flags, &id);
    if (threadId != NULL) {
        *threadId = id;
    }
    return (uintptr_t)thread;
}

extern "C" void _endthreadex(unsigned result) {
    ExitThread(result);
}

// ---- Wide characters (16-bit)

extern "C" size_t PiratesWcslen(const wchar_t* text) {
    size_t length = 0;
    while (text[length] != 0) {
        ++length;
    }
    return length;
}

extern "C" wchar_t* PiratesWcscpy(wchar_t* to, const wchar_t* from) {
    wchar_t* out = to;
    while ((*out++ = *from++) != 0) {
    }
    return to;
}

extern "C" wchar_t* PiratesWcscat(wchar_t* to, const wchar_t* from) {
    PiratesWcscpy(to + PiratesWcslen(to), from);
    return to;
}

extern "C" int PiratesWcscmp(const wchar_t* a, const wchar_t* b) {
    while (*a != 0 && *a == *b) {
        ++a;
        ++b;
    }
    return (int)*a - (int)*b;
}

extern "C" int PiratesWcsncmp(const wchar_t* a, const wchar_t* b, size_t count) {
    for (; count > 0; --count, ++a, ++b) {
        if (*a != *b || *a == 0) {
            return (int)*a - (int)*b;
        }
    }
    return 0;
}

static wchar_t LowerWide(wchar_t c) {
    return c >= 'A' && c <= 'Z' ? (wchar_t)(c + ('a' - 'A')) : c;
}

extern "C" int PiratesWcsicmp(const wchar_t* a, const wchar_t* b) {
    while (*a != 0 && LowerWide(*a) == LowerWide(*b)) {
        ++a;
        ++b;
    }
    return (int)LowerWide(*a) - (int)LowerWide(*b);
}

extern "C" wchar_t* PiratesWcschr(const wchar_t* text, wchar_t c) {
    for (;; ++text) {
        if (*text == c) {
            return (wchar_t*)text;
        }
        if (*text == 0) {
            return NULL;
        }
    }
}

extern "C" wchar_t* PiratesWcsrchr(const wchar_t* text, wchar_t c) {
    const wchar_t* last = NULL;
    for (;; ++text) {
        if (*text == c) {
            last = text;
        }
        if (*text == 0) {
            return (wchar_t*)last;
        }
    }
}

extern "C" int PiratesWcscpyS(wchar_t* to, size_t size, const wchar_t* from) {
    size_t length = PiratesWcslen(from);
    if (size == 0) {
        return 22;
    }
    if (length >= size) {
        to[0] = 0;
        return 34;
    }
    memcpy(to, from, (length + 1) * sizeof(wchar_t));
    return 0;
}

extern "C" int PiratesWcscatS(wchar_t* to, size_t size, const wchar_t* from) {
    size_t used = PiratesWcslen(to);
    return used >= size ? 22 : PiratesWcscpyS(to + used, size - used, from);
}

extern "C" int PiratesWtoi(const wchar_t* text) {
    while (*text == ' ' || *text == '\t') {
        ++text;
    }
    bool negative = *text == '-';
    if (*text == '-' || *text == '+') {
        ++text;
    }
    int value = 0;
    while (*text >= '0' && *text <= '9') {
        value = value * 10 + (*text++ - '0');
    }
    return negative ? -value : value;
}

extern "C" int PiratesIswdigit(wchar_t c) {
    return c >= '0' && c <= '9';
}

// Microsoft's vswprintf without a count: each conversion is formatted by glibc's narrow snprintf and widened, except
// the string and character conversions, whose arguments are wide here ("%s" in a wide format is a wide string).
extern "C" int PiratesVswprintf(wchar_t* buffer, const wchar_t* format, va_list args) {
    wchar_t* out = buffer;
    while (*format != 0) {
        if (*format != '%') {
            *out++ = *format++;
            continue;
        }
        ++format;
        if (*format == '%') {
            *out++ = *format++;
            continue;
        }
        char spec[48] = "%";
        size_t length = 1;
        int stars[2];
        int starCount = 0;
        while (*format != 0 && strchr("-+ #0123456789.*", (char)*format) != NULL && length < 30) {
            if (*format == '*' && starCount < 2) {
                stars[starCount++] = va_arg(args, int);
            }
            spec[length++] = (char)*format++;
        }
        enum { SIZE_Default, SIZE_Short, SIZE_Long, SIZE_LongLong } size = SIZE_Default;
        if (*format == 'h') {
            size = SIZE_Short;
            ++format;
        } else if (*format == 'l') {
            size = SIZE_Long;
            ++format;
            if (*format == 'l') {
                size = SIZE_LongLong;
                ++format;
            }
        } else if (format[0] == 'I' && format[1] == '6' && format[2] == '4') {
            size = SIZE_LongLong;
            format += 3;
        } else if (*format == 'w') {
            size = SIZE_Long;
            ++format;
        }
        wchar_t conversion = *format != 0 ? *format++ : 0;
        char text[512];
        text[0] = '\0';
        // The '*' arguments were taken above, so they go in as numbers.
        char expanded[64];
        {
            size_t at = 0;
            int star = 0;
            for (size_t i = 0; i < length; ++i) {
                if (spec[i] == '*') {
                    at += (size_t)snprintf(expanded + at, sizeof(expanded) - at, "%d", stars[star++]);
                } else {
                    expanded[at++] = spec[i];
                }
            }
            expanded[at] = '\0';
        }
        switch (conversion) {
        case 's':
        case 'S': {
            bool wide = (conversion == 's') != (size == SIZE_Short);
            if (conversion == 'S' && size == SIZE_Long) {
                wide = true;
            }
            int precision = -1;
            const char* dot = strchr(expanded, '.');
            if (dot != NULL) {
                precision = atoi(dot + 1);
            }
            int width = atoi(expanded + 1 + (expanded[1] == '-' ? 1 : 0));
            bool left = expanded[1] == '-';
            size_t count = 0;
            const wchar_t* wideText = NULL;
            const char* narrowText = NULL;
            if (wide) {
                wideText = va_arg(args, const wchar_t*);
                if (wideText == NULL) {
                    wideText = L"(null)";
                }
                count = PiratesWcslen(wideText);
            } else {
                narrowText = va_arg(args, const char*);
                if (narrowText == NULL) {
                    narrowText = "(null)";
                }
                count = strlen(narrowText);
            }
            if (precision >= 0 && count > (size_t)precision) {
                count = (size_t)precision;
            }
            int pad = width > (int)count ? width - (int)count : 0;
            for (int i = 0; !left && i < pad; ++i) {
                *out++ = ' ';
            }
            for (size_t i = 0; i < count; ++i) {
                *out++ = wide ? wideText[i] : (wchar_t)(unsigned char)narrowText[i];
            }
            for (int i = 0; left && i < pad; ++i) {
                *out++ = ' ';
            }
            continue;
        }
        case 'c':
        case 'C':
            *out++ = (wchar_t)va_arg(args, int);
            continue;
        case 'd':
        case 'i':
        case 'u':
        case 'x':
        case 'X':
        case 'o': {
            size_t end = strlen(expanded);
            if (size == SIZE_LongLong) {
                snprintf(expanded + end, sizeof(expanded) - end, "ll%c", (char)conversion);
                snprintf(text, sizeof(text), expanded, va_arg(args, long long));
            } else {
                snprintf(expanded + end, sizeof(expanded) - end, "%c", (char)conversion);
                snprintf(text, sizeof(text), expanded, va_arg(args, int));
            }
            break;
        }
        case 'e':
        case 'E':
        case 'f':
        case 'g':
        case 'G': {
            size_t end = strlen(expanded);
            snprintf(expanded + end, sizeof(expanded) - end, "%c", (char)conversion);
            snprintf(text, sizeof(text), expanded, va_arg(args, double));
            break;
        }
        case 'p':
            snprintf(text, sizeof(text), "%p", va_arg(args, void*));
            break;
        default:
            break;
        }
        for (const char* c = text; *c != '\0'; ++c) {
            *out++ = (wchar_t)(unsigned char)*c;
        }
    }
    *out = 0;
    return (int)(out - buffer);
}

extern "C" int PiratesSwprintf(wchar_t* buffer, const wchar_t* format, ...) {
    va_list args;
    va_start(args, format);
    int length = PiratesVswprintf(buffer, format, args);
    va_end(args);
    return length;
}

// ---- printf, Microsoft's dialect
// Each conversion is handed to glibc on its own with the argument it takes on Windows; wide text (16-bit) is
// narrowed first.

namespace {

struct Output {
    char* buffer;
    size_t size;
    size_t length;  // what the whole text needs, whether it fitted or not

    void Put(const char* text, size_t count) {
        for (size_t i = 0; i < count; ++i) {
            if (length + 1 < size) {
                buffer[length] = text[i];
            }
            ++length;
        }
    }
};

}  // namespace

static int FormatMicrosoft(char* buffer, size_t size, const char* format, va_list args) {
    Output out = {buffer, size, 0};
    while (*format != '\0') {
        if (*format != '%') {
            out.Put(format++, 1);
            continue;
        }
        const char* start = format++;
        if (*format == '%') {
            out.Put(format++, 1);
            continue;
        }
        char spec[64] = "%";
        size_t length = 1;
        while (*format != '\0' && strchr("-+ #0123456789.*", *format) != NULL && length < 40) {
            if (*format == '*') {
                length += (size_t)snprintf(spec + length, sizeof(spec) - length, "%d", va_arg(args, int));
                ++format;
            } else {
                spec[length++] = *format++;
            }
        }
        spec[length] = '\0';
        enum { SIZE_Default, SIZE_Short, SIZE_Long, SIZE_LongLong, SIZE_Pointer } width = SIZE_Default;
        if (*format == 'h') {
            width = SIZE_Short;
            format += format[1] == 'h' ? 2 : 1;
        } else if (*format == 'l') {
            width = SIZE_Long;
            ++format;
            if (*format == 'l') {
                width = SIZE_LongLong;
                ++format;
            }
        } else if (*format == 'w') {
            width = SIZE_Long;
            ++format;
        } else if (format[0] == 'I' && format[1] == '6' && format[2] == '4') {
            width = SIZE_LongLong;
            format += 3;
        } else if (format[0] == 'I' && format[1] == '3' && format[2] == '2') {
            format += 3;
        } else if (*format == 'I' || *format == 'z' || *format == 't' || *format == 'j') {
            width = SIZE_Pointer;
            ++format;
        } else if (*format == 'L') {
            ++format;
        }
        char conversion = *format != '\0' ? *format++ : '\0';
        char text[1024];
        int made = 0;
        switch (conversion) {
        case 's':
        case 'S': {
            bool wide = conversion == 'S' ? width != SIZE_Short : width == SIZE_Long;
            std::string narrowed;
            const char* value;
            if (wide) {
                const wchar_t* wideText = va_arg(args, const wchar_t*);
                if (wideText == NULL) {
                    narrowed = "(null)";
                } else {
                    for (; *wideText != 0; ++wideText) {
                        narrowed += *wideText < 256 ? (char)*wideText : '?';
                    }
                }
                value = narrowed.c_str();
            } else {
                value = va_arg(args, const char*);
                if (value == NULL) {
                    value = "(null)";
                }
            }
            strcat(spec, "s");
            int needed = snprintf(NULL, 0, spec, value);
            if (needed > 0) {
                std::string formatted((size_t)needed + 1, '\0');
                snprintf(&formatted[0], formatted.size(), spec, value);
                out.Put(formatted.data(), (size_t)needed);
            }
            continue;
        }
        case 'c':
        case 'C': {
            int value = va_arg(args, int);
            strcat(spec, "c");
            made = snprintf(text, sizeof(text), spec, value < 256 ? value : '?');
            break;
        }
        case 'd':
        case 'i':
        case 'u':
        case 'x':
        case 'X':
        case 'o': {
            size_t end = strlen(spec);
            if (width == SIZE_LongLong || width == SIZE_Pointer) {
                snprintf(spec + end, sizeof(spec) - end, "ll%c", conversion);
                made = snprintf(text, sizeof(text), spec, va_arg(args, long long));
            } else if (width == SIZE_Short) {
                snprintf(spec + end, sizeof(spec) - end, "h%c", conversion);
                made = snprintf(text, sizeof(text), spec, va_arg(args, int));
            } else {
                // "%ld" is 32-bit on Windows, as the argument the game passes is.
                snprintf(spec + end, sizeof(spec) - end, "%c", conversion);
                made = snprintf(text, sizeof(text), spec, va_arg(args, int));
            }
            break;
        }
        case 'e':
        case 'E':
        case 'f':
        case 'F':
        case 'g':
        case 'G':
        case 'a':
        case 'A': {
            size_t end = strlen(spec);
            snprintf(spec + end, sizeof(spec) - end, "%c", conversion);
            made = snprintf(text, sizeof(text), spec, va_arg(args, double));
            break;
        }
        case 'p':
            // Microsoft prints pointers as upper-case hexadecimal digits without "0x".
            made = snprintf(text, sizeof(text), "%016llX", (unsigned long long)(uintptr_t)va_arg(args, void*));
            break;
        case 'n':
            *va_arg(args, int*) = (int)out.length;
            continue;
        default:
            // Not a conversion: the text as written.
            out.Put(start, (size_t)(format - start));
            continue;
        }
        if (made > 0) {
            out.Put(text, (size_t)made < sizeof(text) ? (size_t)made : sizeof(text) - 1);
        }
    }
    if (size > 0) {
        buffer[out.length < size ? out.length : size - 1] = '\0';
    }
    return (int)out.length;
}

extern "C" int PiratesVsnprintf(char* buffer, size_t size, const char* format, va_list args) {
    return FormatMicrosoft(buffer, size, format, args);
}

extern "C" int PiratesSnprintf(char* buffer, size_t size, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int length = FormatMicrosoft(buffer, size, format, args);
    va_end(args);
    return length;
}

extern "C" int PiratesVsprintf(char* buffer, const char* format, va_list args) {
    return FormatMicrosoft(buffer, (size_t)INT_MAX, format, args);
}

extern "C" int PiratesSprintf(char* buffer, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int length = FormatMicrosoft(buffer, (size_t)INT_MAX, format, args);
    va_end(args);
    return length;
}

// _vsnprintf: -1 when the text (without its terminator) does not fit; terminated only when there is room.
extern "C" int PiratesVsnprintfMs(char* buffer, size_t size, const char* format, va_list args) {
    va_list copy;
    va_copy(copy, args);
    int needed = FormatMicrosoft(NULL, 0, format, copy);
    va_end(copy);
    std::string whole((size_t)needed + 1, '\0');
    FormatMicrosoft(&whole[0], whole.size(), format, args);
    if (buffer == NULL || size == 0) {
        return needed;
    }
    if ((size_t)needed < size) {
        memcpy(buffer, whole.data(), (size_t)needed + 1);
        return needed;
    }
    memcpy(buffer, whole.data(), size);
    return (size_t)needed == size ? needed : -1;
}

extern "C" int PiratesSnprintfMs(char* buffer, size_t size, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int length = PiratesVsnprintfMs(buffer, size, format, args);
    va_end(args);
    return length;
}
