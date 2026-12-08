// kernel32: files, time, threads and what they wait on, as far as the game and the engine call it.
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <vector>

#include "winshim.h"

// ---- Handles
// A HANDLE is a pointer to one of these. Everything that can be waited on shares one lock and one condition: the
// game waits on a handful of events and threads, a few times a frame.

enum HandleKind { HANDLE_File, HANDLE_Mapping, HANDLE_Event, HANDLE_Mutex, HANDLE_Semaphore, HANDLE_Thread,
                  HANDLE_Timer, HANDLE_Find };

struct HandleObject {
    HandleKind kind;
    explicit HandleObject(HandleKind k) : kind(k) {}
    virtual ~HandleObject() {}
};

static std::mutex s_waitLock;
static std::condition_variable s_waitChanged;

struct FileObject : HandleObject {
    int fd;
    FileObject() : HandleObject(HANDLE_File), fd(-1) {}
};

struct MappingObject : HandleObject {
    int fd;
    bool writable;
    MappingObject() : HandleObject(HANDLE_Mapping), fd(-1), writable(false) {}
};

struct EventObject : HandleObject {
    bool manual;
    bool signaled;
    EventObject() : HandleObject(HANDLE_Event), manual(false), signaled(false) {}
};

struct MutexObject : HandleObject {
    pthread_t owner;
    int count;
    MutexObject() : HandleObject(HANDLE_Mutex), owner(), count(0) {}
};

struct SemaphoreObject : HandleObject {
    int count;
    int maximum;
    SemaphoreObject() : HandleObject(HANDLE_Semaphore), count(0), maximum(0) {}
};

struct ThreadObject : HandleObject {
    pthread_t thread;
    LPTHREAD_START_ROUTINE start;
    void* argument;
    DWORD id;
    DWORD exitCode;
    bool finished;
    int suspendCount;
    std::atomic<int> references;
    ThreadObject() : HandleObject(HANDLE_Thread), thread(), start(NULL), argument(NULL), id(0), exitCode(STILL_ACTIVE),
                     finished(false), suspendCount(0), references(2) {}
};

struct TimerObject : HandleObject {
    struct timespec due;
    bool set;
    TimerObject() : HandleObject(HANDLE_Timer), due(), set(false) {}
};

struct FindObject : HandleObject {
    DIR* dir;
    std::string directory;
    std::string pattern;
    FindObject() : HandleObject(HANDLE_Find), dir(NULL) {}
};

static HandleObject* ObjectOf(HANDLE handle) {
    if (handle == NULL || handle == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    return (HandleObject*)handle;
}

template <class T> static T* ObjectOf(HANDLE handle, HandleKind kind) {
    HandleObject* object = ObjectOf(handle);
    return object != NULL && object->kind == kind ? (T*)object : NULL;
}

static thread_local DWORD t_lastError;

DWORD WINAPI GetLastError(void) {
    return t_lastError;
}

void WINAPI SetLastError(DWORD error) {
    t_lastError = error;
}

static DWORD ErrorFromErrno() {
    switch (errno) {
    case ENOENT:
    case ENOTDIR:
        return ERROR_FILE_NOT_FOUND;
    case EACCES:
    case EPERM:
    case EROFS:
        return ERROR_ACCESS_DENIED;
    case EEXIST:
        return ERROR_FILE_EXISTS;
    case ENOSPC:
        return ERROR_DISK_FULL;
    default:
        return ERROR_GEN_FAILURE;
    }
}

// ---- Files

static const long long TICKS_PER_SECOND = 10000000LL;
static const long long EPOCH_DIFFERENCE = 11644473600LL;  // 1601 to 1970, in seconds

static FILETIME FileTimeOf(const struct timespec& time) {
    long long ticks = (time.tv_sec + EPOCH_DIFFERENCE) * TICKS_PER_SECOND + time.tv_nsec / 100;
    FILETIME result;
    result.dwLowDateTime = (DWORD)ticks;
    result.dwHighDateTime = (DWORD)(ticks >> 32);
    return result;
}

static long long TicksOf(const FILETIME* time) {
    return ((long long)time->dwHighDateTime << 32) | time->dwLowDateTime;
}

HANDLE WINAPI CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES, DWORD disposition, DWORD flags,
                          HANDLE) {
    int mode = (access & GENERIC_WRITE) != 0 ? ((access & GENERIC_READ) != 0 ? O_RDWR : O_WRONLY) : O_RDONLY;
    switch (disposition) {
    case CREATE_NEW:
        mode |= O_CREAT | O_EXCL;
        break;
    case CREATE_ALWAYS:
        mode |= O_CREAT | O_TRUNC;
        break;
    case OPEN_ALWAYS:
        mode |= O_CREAT;
        break;
    case TRUNCATE_EXISTING:
        mode |= O_TRUNC;
        break;
    default:
        break;
    }
    std::string path = UnixPath(name);
    int fd = open(path.c_str(), mode | O_CLOEXEC, 0644);
    if (fd < 0) {
        SetLastError(ErrorFromErrno());
        return INVALID_HANDLE_VALUE;
    }
    struct stat info;
    if (fstat(fd, &info) == 0 && S_ISDIR(info.st_mode)) {
        close(fd);
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    if ((flags & FILE_FLAG_DELETE_ON_CLOSE) != 0) {
        unlink(path.c_str());
    }
    FileObject* file = new FileObject;
    file->fd = fd;
    SetLastError(ERROR_SUCCESS);
    return (HANDLE)file;
}

BOOL WINAPI ReadFile(HANDLE handle, LPVOID buffer, DWORD count, LPDWORD read, LPOVERLAPPED) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    if (read != NULL) {
        *read = 0;
    }
    if (file == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    size_t total = 0;
    while (total < count) {
        ssize_t got = ::read(file->fd, (char*)buffer + total, count - total);
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            SetLastError(ErrorFromErrno());
            return FALSE;
        }
        if (got == 0) {
            break;
        }
        total += (size_t)got;
    }
    if (read != NULL) {
        *read = (DWORD)total;
    }
    return TRUE;
}

BOOL WINAPI WriteFile(HANDLE handle, LPCVOID buffer, DWORD count, LPDWORD written, LPOVERLAPPED) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    if (written != NULL) {
        *written = 0;
    }
    if (file == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    size_t total = 0;
    while (total < count) {
        ssize_t put = ::write(file->fd, (const char*)buffer + total, count - total);
        if (put < 0) {
            if (errno == EINTR) {
                continue;
            }
            SetLastError(ErrorFromErrno());
            return FALSE;
        }
        total += (size_t)put;
    }
    if (written != NULL) {
        *written = (DWORD)total;
    }
    return TRUE;
}

BOOL WINAPI SetFilePointerEx(HANDLE handle, LARGE_INTEGER distance, PLARGE_INTEGER newPosition, DWORD method) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    if (file == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    off_t position = lseek(file->fd, distance.QuadPart,
                           method == FILE_BEGIN ? SEEK_SET : method == FILE_CURRENT ? SEEK_CUR : SEEK_END);
    if (position < 0) {
        SetLastError(ERROR_NEGATIVE_SEEK);
        return FALSE;
    }
    if (newPosition != NULL) {
        newPosition->QuadPart = position;
    }
    return TRUE;
}

DWORD WINAPI SetFilePointer(HANDLE handle, LONG distance, LPLONG distanceHigh, DWORD method) {
    LARGE_INTEGER wide;
    wide.QuadPart = distanceHigh != NULL ? (((long long)*distanceHigh << 32) | (DWORD)distance) : (long long)distance;
    LARGE_INTEGER position;
    if (!SetFilePointerEx(handle, wide, &position, method)) {
        return INVALID_SET_FILE_POINTER;
    }
    if (distanceHigh != NULL) {
        *distanceHigh = (LONG)(position.QuadPart >> 32);
    }
    SetLastError(ERROR_SUCCESS);
    return (DWORD)position.QuadPart;
}

DWORD WINAPI GetFileSize(HANDLE handle, LPDWORD sizeHigh) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    struct stat info;
    if (file == NULL || fstat(file->fd, &info) != 0) {
        SetLastError(ERROR_INVALID_HANDLE);
        return INVALID_FILE_SIZE;
    }
    if (sizeHigh != NULL) {
        *sizeHigh = (DWORD)((unsigned long long)info.st_size >> 32);
    }
    SetLastError(ERROR_SUCCESS);
    return (DWORD)info.st_size;
}

BOOL WINAPI SetEndOfFile(HANDLE handle) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    return file != NULL && ftruncate(file->fd, lseek(file->fd, 0, SEEK_CUR)) == 0;
}

BOOL WINAPI FlushFileBuffers(HANDLE handle) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    return file != NULL && fsync(file->fd) == 0;
}

BOOL WINAPI GetFileTime(HANDLE handle, LPFILETIME creation, LPFILETIME access, LPFILETIME write) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    struct stat info;
    if (file == NULL || fstat(file->fd, &info) != 0) {
        FILETIME zero = {0, 0};
        if (creation != NULL) {
            *creation = zero;
        }
        if (access != NULL) {
            *access = zero;
        }
        if (write != NULL) {
            *write = zero;
        }
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (creation != NULL) {
        *creation = FileTimeOf(info.st_ctim);
    }
    if (access != NULL) {
        *access = FileTimeOf(info.st_atim);
    }
    if (write != NULL) {
        *write = FileTimeOf(info.st_mtim);
    }
    return TRUE;
}

LONG WINAPI CompareFileTime(const FILETIME* a, const FILETIME* b) {
    long long left = TicksOf(a);
    long long right = TicksOf(b);
    return left < right ? -1 : left > right ? 1 : 0;
}

static void SystemTimeOf(const struct tm& parts, int milliseconds, LPSYSTEMTIME out) {
    out->wYear = (WORD)(parts.tm_year + 1900);
    out->wMonth = (WORD)(parts.tm_mon + 1);
    out->wDayOfWeek = (WORD)parts.tm_wday;
    out->wDay = (WORD)parts.tm_mday;
    out->wHour = (WORD)parts.tm_hour;
    out->wMinute = (WORD)parts.tm_min;
    out->wSecond = (WORD)parts.tm_sec;
    out->wMilliseconds = (WORD)milliseconds;
}

BOOL WINAPI FileTimeToSystemTime(const FILETIME* fileTime, LPSYSTEMTIME systemTime) {
    long long ticks = TicksOf(fileTime);
    time_t seconds = (time_t)(ticks / TICKS_PER_SECOND - EPOCH_DIFFERENCE);
    struct tm parts;
    gmtime_r(&seconds, &parts);
    SystemTimeOf(parts, (int)(ticks % TICKS_PER_SECOND / 10000), systemTime);
    return TRUE;
}

BOOL WINAPI FileTimeToLocalFileTime(const FILETIME* utc, LPFILETIME local) {
    long long ticks = TicksOf(utc);
    time_t seconds = (time_t)(ticks / TICKS_PER_SECOND - EPOCH_DIFFERENCE);
    struct tm parts;
    localtime_r(&seconds, &parts);
    ticks += (long long)parts.tm_gmtoff * TICKS_PER_SECOND;
    local->dwLowDateTime = (DWORD)ticks;
    local->dwHighDateTime = (DWORD)(ticks >> 32);
    return TRUE;
}

void WINAPI GetSystemTime(LPSYSTEMTIME out) {
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    struct tm parts;
    gmtime_r(&now.tv_sec, &parts);
    SystemTimeOf(parts, (int)(now.tv_nsec / 1000000), out);
}

void WINAPI GetLocalTime(LPSYSTEMTIME out) {
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    struct tm parts;
    localtime_r(&now.tv_sec, &parts);
    SystemTimeOf(parts, (int)(now.tv_nsec / 1000000), out);
}

static struct tm TmOf(const SYSTEMTIME* time) {
    struct tm parts = {};
    if (time == NULL) {
        time_t now = ::time(NULL);
        localtime_r(&now, &parts);
        return parts;
    }
    parts.tm_year = time->wYear - 1900;
    parts.tm_mon = time->wMonth - 1;
    parts.tm_mday = time->wDay;
    parts.tm_hour = time->wHour;
    parts.tm_min = time->wMinute;
    parts.tm_sec = time->wSecond;
    parts.tm_wday = time->wDayOfWeek;
    return parts;
}

// The saved game list shows these; the locale's own short date and time are what Windows gives with no format.
int WINAPI GetDateFormatA(LCID, DWORD, const SYSTEMTIME* time, LPCSTR, LPSTR out, int size) {
    struct tm parts = TmOf(time);
    char text[64];
    strftime(text, sizeof(text), "%Y-%m-%d", &parts);
    if (size == 0) {
        return (int)strlen(text) + 1;
    }
    snprintf(out, (size_t)size, "%s", text);
    return (int)strlen(out) + 1;
}

int WINAPI GetTimeFormatA(LCID, DWORD flags, const SYSTEMTIME* time, LPCSTR, LPSTR out, int size) {
    struct tm parts = TmOf(time);
    char text[64];
    strftime(text, sizeof(text), (flags & TIME_NOSECONDS) != 0 ? "%H:%M" : "%H:%M:%S", &parts);
    if (size == 0) {
        return (int)strlen(text) + 1;
    }
    snprintf(out, (size_t)size, "%s", text);
    return (int)strlen(out) + 1;
}

DWORD WINAPI GetFileAttributesA(LPCSTR name) {
    struct stat info;
    if (stat(UnixPath(name).c_str(), &info) != 0) {
        SetLastError(ErrorFromErrno());
        return INVALID_FILE_ATTRIBUTES;
    }
    DWORD attributes = S_ISDIR(info.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (access(UnixPath(name).c_str(), W_OK) != 0) {
        attributes |= FILE_ATTRIBUTE_READONLY;
    }
    return attributes;
}

BOOL WINAPI CreateDirectoryA(LPCSTR name, LPSECURITY_ATTRIBUTES) {
    if (mkdir(UnixPath(name).c_str(), 0755) != 0) {
        SetLastError(errno == EEXIST ? ERROR_ALREADY_EXISTS : ErrorFromErrno());
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI DeleteFileA(LPCSTR name) {
    if (unlink(UnixPath(name).c_str()) != 0) {
        SetLastError(ErrorFromErrno());
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI CopyFileExA(LPCSTR from, LPCSTR to, LPPROGRESS_ROUTINE progress, LPVOID context, LPBOOL cancel,
                        DWORD flags) {
    int in = open(UnixPath(from).c_str(), O_RDONLY | O_CLOEXEC);
    if (in < 0) {
        SetLastError(ErrorFromErrno());
        return FALSE;
    }
    int out = open(UnixPath(to).c_str(),
                   O_WRONLY | O_CREAT | O_CLOEXEC | ((flags & COPY_FILE_FAIL_IF_EXISTS) != 0 ? O_EXCL : O_TRUNC), 0644);
    if (out < 0) {
        SetLastError(ErrorFromErrno());
        close(in);
        return FALSE;
    }
    struct stat info;
    fstat(in, &info);
    LARGE_INTEGER total;
    total.QuadPart = info.st_size;
    LARGE_INTEGER done;
    done.QuadPart = 0;
    std::vector<char> buffer(1 << 20);
    bool ok = true;
    for (;;) {
        ssize_t got = read(in, buffer.data(), buffer.size());
        if (got <= 0) {
            ok = got == 0;
            break;
        }
        if (write(out, buffer.data(), (size_t)got) != got) {
            ok = false;
            break;
        }
        done.QuadPart += got;
        if (progress != NULL) {
            DWORD answer = progress(total, done, total, done, 1, CALLBACK_CHUNK_FINISHED, NULL, NULL, context);
            if (answer == PROGRESS_CANCEL || answer == PROGRESS_STOP) {
                ok = false;
                break;
            }
        }
        if (cancel != NULL && *cancel) {
            ok = false;
            break;
        }
    }
    close(in);
    close(out);
    if (!ok) {
        unlink(UnixPath(to).c_str());
        SetLastError(ERROR_REQUEST_ABORTED);
    }
    return ok;
}

BOOL WINAPI CopyFileA(LPCSTR from, LPCSTR to, BOOL failIfExists) {
    return CopyFileExA(from, to, NULL, NULL, NULL, failIfExists ? COPY_FILE_FAIL_IF_EXISTS : 0);
}

static bool NextFound(FindObject* find, LPWIN32_FIND_DATAA data) {
    while (struct dirent* entry = readdir(find->dir)) {
        if (fnmatch(find->pattern.c_str(), entry->d_name, FNM_CASEFOLD) != 0) {
            continue;
        }
        struct stat info;
        if (stat((find->directory + "/" + entry->d_name).c_str(), &info) != 0) {
            continue;
        }
        memset(data, 0, sizeof(*data));
        data->dwFileAttributes = S_ISDIR(info.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        data->ftCreationTime = FileTimeOf(info.st_ctim);
        data->ftLastAccessTime = FileTimeOf(info.st_atim);
        data->ftLastWriteTime = FileTimeOf(info.st_mtim);
        data->nFileSizeHigh = (DWORD)((unsigned long long)info.st_size >> 32);
        data->nFileSizeLow = (DWORD)info.st_size;
        snprintf(data->cFileName, sizeof(data->cFileName), "%s", entry->d_name);
        return true;
    }
    return false;
}

HANDLE WINAPI FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA data) {
    std::string path = pattern;
    for (char& c : path) {
        if (c == '\\') {
            c = '/';
        }
    }
    size_t slash = path.rfind('/');
    FindObject* find = new FindObject;
    find->directory = slash == std::string::npos ? "." : UnixPath(path.substr(0, slash + 1).c_str());
    find->pattern = slash == std::string::npos ? path : path.substr(slash + 1);
    // "*.*" is every name on Windows, with a dot or without.
    if (find->pattern == "*.*") {
        find->pattern = "*";
    }
    find->dir = opendir(find->directory.c_str());
    if (find->dir == NULL || !NextFound(find, data)) {
        if (find->dir != NULL) {
            closedir(find->dir);
        }
        delete find;
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    return (HANDLE)find;
}

BOOL WINAPI FindNextFileA(HANDLE handle, LPWIN32_FIND_DATAA data) {
    FindObject* find = ObjectOf<FindObject>(handle, HANDLE_Find);
    if (find == NULL || !NextFound(find, data)) {
        SetLastError(ERROR_NO_MORE_FILES);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI FindClose(HANDLE handle) {
    FindObject* find = ObjectOf<FindObject>(handle, HANDLE_Find);
    if (find == NULL) {
        return FALSE;
    }
    closedir(find->dir);
    delete find;
    return TRUE;
}

UINT WINAPI GetTempFileNameA(LPCSTR directory, LPCSTR prefix, UINT unique, LPSTR out) {
    static std::atomic<unsigned> s_counter(0);
    for (int attempt = 0; attempt < 1000; ++attempt) {
        unsigned number = unique != 0 ? unique : ((unsigned)getpid() * 31 + ++s_counter) & 0xffff;
        snprintf(out, MAX_PATH, "%s\\%.3s%04X.tmp", directory, prefix, number);
        if (unique != 0) {
            return number;
        }
        int fd = open(UnixPath(out).c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
        if (fd >= 0) {
            close(fd);
            return number;
        }
    }
    return 0;
}

DWORD WINAPI GetCurrentDirectoryA(DWORD size, LPSTR out) {
    char unixPath[4096];
    if (getcwd(unixPath, sizeof(unixPath)) == NULL) {
        return 0;
    }
    std::string path = WindowsPath(unixPath);
    if (path.size() + 1 > size) {
        return (DWORD)path.size() + 1;
    }
    strcpy(out, path.c_str());
    return (DWORD)path.size();
}

BOOL WINAPI SetCurrentDirectoryA(LPCSTR path) {
    if (chdir(UnixPath(path).c_str()) != 0) {
        SetLastError(ErrorFromErrno());
        return FALSE;
    }
    return TRUE;
}

HANDLE WINAPI CreateFileMappingA(HANDLE fileHandle, LPSECURITY_ATTRIBUTES, DWORD protection, DWORD, DWORD, LPCSTR) {
    FileObject* file = ObjectOf<FileObject>(fileHandle, HANDLE_File);
    if (file == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    MappingObject* mapping = new MappingObject;
    mapping->fd = dup(file->fd);
    mapping->writable = (protection & (PAGE_READWRITE | PAGE_WRITECOPY)) != 0;
    return (HANDLE)mapping;
}

// The view's length has to be known again at UnmapViewOfFile, which only gets the address.
static std::mutex s_viewLock;
static std::vector<std::pair<void*, size_t>> s_views;

LPVOID WINAPI MapViewOfFile(HANDLE handle, DWORD access, DWORD offsetHigh, DWORD offsetLow, SIZE_T length) {
    MappingObject* mapping = ObjectOf<MappingObject>(handle, HANDLE_Mapping);
    struct stat info;
    if (mapping == NULL || fstat(mapping->fd, &info) != 0) {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    off_t offset = (off_t)(((unsigned long long)offsetHigh << 32) | offsetLow);
    if (length == 0) {
        length = (size_t)(info.st_size - offset);
    }
    if (length == 0) {
        SetLastError(ERROR_MAPPED_ALIGNMENT);
        return NULL;
    }
    int protection = PROT_READ | ((access & (FILE_MAP_WRITE | FILE_MAP_COPY)) != 0 ? PROT_WRITE : 0);
    int flags = (access & FILE_MAP_COPY) != 0 || (access & FILE_MAP_WRITE) == 0 ? MAP_PRIVATE : MAP_SHARED;
    void* view = mmap(NULL, length, protection, flags, mapping->fd, offset);
    if (view == MAP_FAILED) {
        SetLastError(ErrorFromErrno());
        return NULL;
    }
    std::lock_guard<std::mutex> lock(s_viewLock);
    s_views.push_back(std::make_pair(view, length));
    return view;
}

BOOL WINAPI UnmapViewOfFile(LPCVOID address) {
    std::lock_guard<std::mutex> lock(s_viewLock);
    for (size_t i = 0; i < s_views.size(); ++i) {
        if (s_views[i].first == address) {
            munmap(s_views[i].first, s_views[i].second);
            s_views.erase(s_views.begin() + (long)i);
            return TRUE;
        }
    }
    return FALSE;
}

// ---- Time

static struct timespec MonotonicNow() {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now;
}

static const struct timespec s_startTime = MonotonicNow();

// Milliseconds since the program started, plus a day: GetTickCount is since boot on Windows, and code that
// subtracts a few seconds from it at startup must not wrap.
static unsigned long long MillisecondsNow() {
    struct timespec now = MonotonicNow();
    long long elapsed = (now.tv_sec - s_startTime.tv_sec) * 1000LL + (now.tv_nsec - s_startTime.tv_nsec) / 1000000;
    return (unsigned long long)elapsed + 86400000ULL;
}

DWORD WINAPI GetTickCount(void) {
    return (DWORD)MillisecondsNow();
}

extern "C" DWORD WINAPI timeGetTime(void) {
    return (DWORD)MillisecondsNow();
}

BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER* frequency) {
    frequency->QuadPart = 1000000000LL;
    return TRUE;
}

BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER* counter) {
    struct timespec now = MonotonicNow();
    counter->QuadPart = (now.tv_sec - s_startTime.tv_sec) * 1000000000LL + (now.tv_nsec - s_startTime.tv_nsec) +
                        86400LL * 1000000000LL;
    return TRUE;
}

void WINAPI Sleep(DWORD milliseconds) {
    if (milliseconds == 0) {
        sched_yield();
        return;
    }
    struct timespec time = {(time_t)(milliseconds / 1000), (long)(milliseconds % 1000) * 1000000L};
    while (nanosleep(&time, &time) != 0 && errno == EINTR) {
    }
}

DWORD WINAPI SleepEx(DWORD milliseconds, BOOL) {
    Sleep(milliseconds);
    return 0;
}

// ---- Threads

static std::atomic<DWORD> s_nextThreadId(1000);
static thread_local DWORD t_threadId;
static thread_local ThreadObject* t_thread;
static const int SUSPEND_SIGNAL = SIGUSR1;

DWORD WINAPI GetCurrentThreadId(void) {
    if (t_threadId == 0) {
        t_threadId = s_nextThreadId++;
    }
    return t_threadId;
}

static void ReleaseThread(ThreadObject* thread) {
    if (--thread->references == 0) {
        delete thread;
    }
}

// SuspendThread: the thread parks itself in this handler until its suspend count is back to zero.
static void SuspendHandler(int) {
    ThreadObject* thread = t_thread;
    if (thread == NULL) {
        return;
    }
    int saved = errno;
    while (__atomic_load_n(&thread->suspendCount, __ATOMIC_SEQ_CST) > 0) {
        struct timespec nap = {0, 1000000};
        nanosleep(&nap, NULL);
    }
    errno = saved;
}

static void* ThreadEntry(void* parameter) {
    ThreadObject* thread = (ThreadObject*)parameter;
    t_thread = thread;
    t_threadId = thread->id;
    // Created suspended: wait for the first ResumeThread.
    {
        std::unique_lock<std::mutex> lock(s_waitLock);
        s_waitChanged.wait(lock, [thread] { return thread->suspendCount <= 0; });
    }
    DWORD result = thread->start(thread->argument);
    {
        std::lock_guard<std::mutex> lock(s_waitLock);
        thread->exitCode = result;
        thread->finished = true;
    }
    s_waitChanged.notify_all();
    ReleaseThread(thread);
    return NULL;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T stackSize, LPTHREAD_START_ROUTINE start, LPVOID argument,
                           DWORD flags, LPDWORD threadId) {
    static bool s_handlerInstalled;
    if (!s_handlerInstalled) {
        struct sigaction action = {};
        action.sa_handler = SuspendHandler;
        action.sa_flags = SA_RESTART;
        sigaction(SUSPEND_SIGNAL, &action, NULL);
        s_handlerInstalled = true;
    }
    ThreadObject* thread = new ThreadObject;
    thread->start = start;
    thread->argument = argument;
    thread->id = s_nextThreadId++;
    thread->suspendCount = (flags & CREATE_SUSPENDED) != 0 ? 1 : 0;
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    // The game's threads were sized for Windows' 1 MB default; glibc's default (8 MB) is at least that.
    if (stackSize > 8u * 1024 * 1024) {
        pthread_attr_setstacksize(&attributes, stackSize);
    }
    int error = pthread_create(&thread->thread, &attributes, ThreadEntry, thread);
    pthread_attr_destroy(&attributes);
    if (error != 0) {
        delete thread;
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    if (threadId != NULL) {
        *threadId = thread->id;
    }
    return (HANDLE)thread;
}

DWORD WINAPI ResumeThread(HANDLE handle) {
    ThreadObject* thread = ObjectOf<ThreadObject>(handle, HANDLE_Thread);
    if (thread == NULL) {
        return (DWORD)-1;
    }
    int previous;
    {
        std::lock_guard<std::mutex> lock(s_waitLock);
        previous = thread->suspendCount;
        if (previous > 0) {
            __atomic_store_n(&thread->suspendCount, previous - 1, __ATOMIC_SEQ_CST);
        }
    }
    s_waitChanged.notify_all();
    return (DWORD)previous;
}

DWORD WINAPI SuspendThread(HANDLE handle) {
    ThreadObject* thread = ObjectOf<ThreadObject>(handle, HANDLE_Thread);
    if (thread == NULL) {
        return (DWORD)-1;
    }
    std::lock_guard<std::mutex> lock(s_waitLock);
    int previous = thread->suspendCount;
    __atomic_store_n(&thread->suspendCount, previous + 1, __ATOMIC_SEQ_CST);
    if (previous == 0 && !thread->finished) {
        pthread_kill(thread->thread, SUSPEND_SIGNAL);
    }
    return (DWORD)previous;
}

void WINAPI ExitThread(DWORD code) {
    ThreadObject* thread = t_thread;
    if (thread != NULL) {
        {
            std::lock_guard<std::mutex> lock(s_waitLock);
            thread->exitCode = code;
            thread->finished = true;
        }
        s_waitChanged.notify_all();
        ReleaseThread(thread);
    }
    pthread_exit(NULL);
}

BOOL WINAPI GetExitCodeThread(HANDLE handle, LPDWORD code) {
    ThreadObject* thread = ObjectOf<ThreadObject>(handle, HANDLE_Thread);
    if (thread == NULL) {
        return FALSE;
    }
    std::lock_guard<std::mutex> lock(s_waitLock);
    *code = thread->finished ? thread->exitCode : STILL_ACTIVE;
    return TRUE;
}

BOOL WINAPI SetThreadPriority(HANDLE, int) {
    return TRUE;
}

// ---- Events, mutexes, semaphores, timers

static HANDLE NewEvent(BOOL manual, BOOL initial) {
    EventObject* event = new EventObject;
    event->manual = manual != FALSE;
    event->signaled = initial != FALSE;
    return (HANDLE)event;
}

HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES, BOOL manual, BOOL initial, LPCSTR) {
    return NewEvent(manual, initial);
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES, BOOL manual, BOOL initial, LPCWSTR) {
    return NewEvent(manual, initial);
}

BOOL WINAPI SetEvent(HANDLE handle) {
    EventObject* event = ObjectOf<EventObject>(handle, HANDLE_Event);
    if (event == NULL) {
        return FALSE;
    }
    {
        std::lock_guard<std::mutex> lock(s_waitLock);
        event->signaled = true;
    }
    s_waitChanged.notify_all();
    return TRUE;
}

BOOL WINAPI ResetEvent(HANDLE handle) {
    EventObject* event = ObjectOf<EventObject>(handle, HANDLE_Event);
    if (event == NULL) {
        return FALSE;
    }
    std::lock_guard<std::mutex> lock(s_waitLock);
    event->signaled = false;
    return TRUE;
}

// A named mutex is how the game sees a second copy of itself (SingleInstance.cpp): the name is a lock file here.
HANDLE WINAPI CreateMutexA(LPSECURITY_ATTRIBUTES, BOOL owned, LPCSTR name) {
    MutexObject* mutex = new MutexObject;
    if (owned) {
        mutex->owner = pthread_self();
        mutex->count = 1;
    }
    SetLastError(ERROR_SUCCESS);
    if (name != NULL) {
        const char* runtime = getenv("XDG_RUNTIME_DIR");
        std::string path = std::string(runtime != NULL ? runtime : "/tmp") + "/pirates64-";
        for (const char* c = name; *c != '\0'; ++c) {
            path += isalnum((unsigned char)*c) ? *c : '_';
        }
        path += ".lock";
        int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0) {
            struct flock lock = {};
            lock.l_type = F_WRLCK;
            lock.l_whence = SEEK_SET;
            if (fcntl(fd, F_SETLK, &lock) != 0) {
                close(fd);
                SetLastError(ERROR_ALREADY_EXISTS);
            }
            // The descriptor stays open for the life of the process: that is the lock.
        }
    }
    return (HANDLE)mutex;
}

BOOL WINAPI ReleaseMutex(HANDLE handle) {
    MutexObject* mutex = ObjectOf<MutexObject>(handle, HANDLE_Mutex);
    if (mutex == NULL) {
        return FALSE;
    }
    {
        std::lock_guard<std::mutex> lock(s_waitLock);
        if (mutex->count == 0 || !pthread_equal(mutex->owner, pthread_self())) {
            return FALSE;
        }
        --mutex->count;
    }
    s_waitChanged.notify_all();
    return TRUE;
}

HANDLE WINAPI CreateSemaphoreA(LPSECURITY_ATTRIBUTES, LONG initial, LONG maximum, LPCSTR) {
    SemaphoreObject* semaphore = new SemaphoreObject;
    semaphore->count = initial;
    semaphore->maximum = maximum;
    return (HANDLE)semaphore;
}

BOOL WINAPI ReleaseSemaphore(HANDLE handle, LONG count, LPLONG previous) {
    SemaphoreObject* semaphore = ObjectOf<SemaphoreObject>(handle, HANDLE_Semaphore);
    if (semaphore == NULL) {
        return FALSE;
    }
    {
        std::lock_guard<std::mutex> lock(s_waitLock);
        if (semaphore->count + count > semaphore->maximum) {
            return FALSE;
        }
        if (previous != NULL) {
            *previous = semaphore->count;
        }
        semaphore->count += count;
    }
    s_waitChanged.notify_all();
    return TRUE;
}

HANDLE WINAPI CreateWaitableTimerExW(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD) {
    return (HANDLE) new TimerObject;
}

BOOL WINAPI SetWaitableTimer(HANDLE handle, const LARGE_INTEGER* dueTime, LONG, PTIMERAPCROUTINE, LPVOID, BOOL) {
    TimerObject* timer = ObjectOf<TimerObject>(handle, HANDLE_Timer);
    // Only relative times (negative, in 100 ns) are asked for.
    if (timer == NULL || dueTime->QuadPart > 0) {
        return FALSE;
    }
    long long nanoseconds = -dueTime->QuadPart * 100;
    struct timespec due = MonotonicNow();
    due.tv_sec += (time_t)(nanoseconds / 1000000000LL);
    due.tv_nsec += (long)(nanoseconds % 1000000000LL);
    if (due.tv_nsec >= 1000000000L) {
        due.tv_nsec -= 1000000000L;
        ++due.tv_sec;
    }
    std::lock_guard<std::mutex> lock(s_waitLock);
    timer->due = due;
    timer->set = true;
    return TRUE;
}

// Whether the object lets a waiter through now, taking what it takes (s_waitLock held).
static bool TryAcquire(HandleObject* object) {
    switch (object->kind) {
    case HANDLE_Event: {
        EventObject* event = (EventObject*)object;
        if (!event->signaled) {
            return false;
        }
        if (!event->manual) {
            event->signaled = false;
        }
        return true;
    }
    case HANDLE_Mutex: {
        MutexObject* mutex = (MutexObject*)object;
        if (mutex->count > 0 && !pthread_equal(mutex->owner, pthread_self())) {
            return false;
        }
        mutex->owner = pthread_self();
        ++mutex->count;
        return true;
    }
    case HANDLE_Semaphore: {
        SemaphoreObject* semaphore = (SemaphoreObject*)object;
        if (semaphore->count <= 0) {
            return false;
        }
        --semaphore->count;
        return true;
    }
    case HANDLE_Thread:
        return ((ThreadObject*)object)->finished;
    default:
        return false;
    }
}

DWORD WINAPI WaitForMultipleObjects(DWORD count, const HANDLE* handles, BOOL waitAll, DWORD milliseconds) {
    // A lone timer is a sleep to an absolute time: no need for the shared lock.
    if (count == 1) {
        TimerObject* timer = ObjectOf<TimerObject>(handles[0], HANDLE_Timer);
        if (timer != NULL) {
            struct timespec due;
            {
                std::lock_guard<std::mutex> lock(s_waitLock);
                if (!timer->set) {
                    return WAIT_TIMEOUT;
                }
                due = timer->due;
                timer->set = false;
            }
            while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &due, NULL) == EINTR) {
            }
            return WAIT_OBJECT_0;
        }
    }
    std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds == INFINITE ? 0 : milliseconds);
    std::unique_lock<std::mutex> lock(s_waitLock);
    for (;;) {
        if (!waitAll) {
            for (DWORD i = 0; i < count; ++i) {
                HandleObject* object = ObjectOf(handles[i]);
                if (object != NULL && TryAcquire(object)) {
                    return WAIT_OBJECT_0 + i;
                }
            }
        } else {
            // All at once or none: the game only ever waits for one of several, so this is the simple form.
            bool all = true;
            for (DWORD i = 0; i < count && all; ++i) {
                HandleObject* object = ObjectOf(handles[i]);
                all = object != NULL && (object->kind == HANDLE_Thread ? ((ThreadObject*)object)->finished
                                         : object->kind == HANDLE_Event ? ((EventObject*)object)->signaled : false);
            }
            if (all) {
                for (DWORD i = 0; i < count; ++i) {
                    TryAcquire(ObjectOf(handles[i]));
                }
                return WAIT_OBJECT_0;
            }
        }
        if (milliseconds == INFINITE) {
            s_waitChanged.wait(lock);
        } else if (milliseconds == 0 || s_waitChanged.wait_until(lock, deadline) == std::cv_status::timeout) {
            if (milliseconds != 0) {
                // One last look: the state may have changed with the timeout.
                for (DWORD i = 0; !waitAll && i < count; ++i) {
                    HandleObject* object = ObjectOf(handles[i]);
                    if (object != NULL && TryAcquire(object)) {
                        return WAIT_OBJECT_0 + i;
                    }
                }
            }
            return WAIT_TIMEOUT;
        }
    }
}

DWORD WINAPI WaitForSingleObject(HANDLE handle, DWORD milliseconds) {
    if (ObjectOf(handle) == NULL) {
        return WAIT_FAILED;
    }
    return WaitForMultipleObjects(1, &handle, FALSE, milliseconds);
}

BOOL WINAPI CloseHandle(HANDLE handle) {
    HandleObject* object = ObjectOf(handle);
    if (object == NULL) {
        return FALSE;
    }
    switch (object->kind) {
    case HANDLE_File:
        close(((FileObject*)object)->fd);
        break;
    case HANDLE_Mapping:
        close(((MappingObject*)object)->fd);
        break;
    case HANDLE_Thread:
        ReleaseThread((ThreadObject*)object);
        return TRUE;
    case HANDLE_Find:
        return FindClose(handle);
    default:
        break;
    }
    delete object;
    return TRUE;
}

// ---- Critical sections, SRW locks, thread-local storage
// A CRITICAL_SECTION holds a pointer to a recursive pthread mutex in its first field.

static pthread_mutex_t* MutexOf(LPCRITICAL_SECTION section) {
    return *(pthread_mutex_t**)section;
}

void WINAPI InitializeCriticalSection(LPCRITICAL_SECTION section) {
    pthread_mutex_t* mutex = new pthread_mutex_t;
    pthread_mutexattr_t attributes;
    pthread_mutexattr_init(&attributes);
    pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(mutex, &attributes);
    pthread_mutexattr_destroy(&attributes);
    memset(section, 0, sizeof(*section));
    *(pthread_mutex_t**)section = mutex;
}

void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION section) {
    pthread_mutex_t* mutex = MutexOf(section);
    if (mutex != NULL) {
        pthread_mutex_destroy(mutex);
        delete mutex;
        *(pthread_mutex_t**)section = NULL;
    }
}

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION section) {
    // A section of a global object can be entered before its constructor ran, or after its destructor.
    if (MutexOf(section) == NULL) {
        InitializeCriticalSection(section);
    }
    pthread_mutex_lock(MutexOf(section));
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION section) {
    if (MutexOf(section) != NULL) {
        pthread_mutex_unlock(MutexOf(section));
    }
}

void WINAPI AcquireSRWLockExclusive(PSRWLOCK lock) {
    std::atomic<void*>* word = (std::atomic<void*>*)&lock->Ptr;
    void* expected = NULL;
    int spins = 0;
    while (!word->compare_exchange_weak(expected, (void*)1)) {
        expected = NULL;
        if (++spins > 64) {
            sched_yield();
        }
    }
}

void WINAPI ReleaseSRWLockExclusive(PSRWLOCK lock) {
    ((std::atomic<void*>*)&lock->Ptr)->store(NULL);
}

DWORD WINAPI TlsAlloc(void) {
    pthread_key_t key;
    if (pthread_key_create(&key, NULL) != 0) {
        return TLS_OUT_OF_INDEXES;
    }
    return (DWORD)key;
}

BOOL WINAPI TlsFree(DWORD index) {
    return pthread_key_delete((pthread_key_t)index) == 0;
}

LPVOID WINAPI TlsGetValue(DWORD index) {
    SetLastError(ERROR_SUCCESS);
    return pthread_getspecific((pthread_key_t)index);
}

BOOL WINAPI TlsSetValue(DWORD index, LPVOID value) {
    return pthread_setspecific((pthread_key_t)index, value) == 0;
}

// ---- Modules
// The only library the game really loads is Direct3D 9, which is DXVK's shared object here. The rest (Steam's API,
// the session notifications) are not there: the game carries on without each.

struct ModuleObject {
    void* library;
};

static ModuleObject s_mainModule;

HMODULE WINAPI LoadLibraryA(LPCSTR name) {
    if (strcasecmp(name, "d3d9.dll") == 0) {
        void* library = dlopen("libdxvk_d3d9.so.0", RTLD_NOW | RTLD_GLOBAL);
        if (library == NULL) {
            fprintf(stderr, "pirates64: %s\n", dlerror());
            SetLastError(ERROR_MOD_NOT_FOUND);
            return NULL;
        }
        ModuleObject* module = new ModuleObject;
        module->library = library;
        return (HMODULE)module;
    }
    SetLastError(ERROR_MOD_NOT_FOUND);
    return NULL;
}

FARPROC WINAPI GetProcAddress(HMODULE handle, LPCSTR name) {
    ModuleObject* module = (ModuleObject*)handle;
    if (module == NULL || module->library == NULL) {
        return NULL;
    }
    return (FARPROC)dlsym(module->library, name);
}

BOOL WINAPI FreeLibrary(HMODULE handle) {
    ModuleObject* module = (ModuleObject*)handle;
    if (module != NULL && module != &s_mainModule) {
        // DXVK stays loaded: its threads and Vulkan objects outlive the game's last use of the handle.
        delete module;
    }
    return TRUE;
}

HMODULE WINAPI GetModuleHandleA(LPCSTR name) {
    return name == NULL ? (HMODULE)&s_mainModule : NULL;
}

// The program is "pirates64.exe" in the game's folder as far as the game can tell (it finds its data beside
// itself); UnixPath sends that one name to the real executable.
std::string g_gameFolder;

DWORD WINAPI GetModuleFileNameA(HMODULE, LPSTR out, DWORD size) {
    std::string path = WindowsPath(g_gameFolder) + "\\pirates64.exe";
    snprintf(out, size, "%s", path.c_str());
    return (DWORD)strlen(out);
}

BOOL WINAPI VirtualProtect(LPVOID, SIZE_T, DWORD, PDWORD previous) {
    if (previous != NULL) {
        *previous = PAGE_READWRITE;
    }
    return TRUE;
}

// ---- The rest

static std::string s_commandLine;

void SetCommandLine(int argc, char** argv) {
    s_commandLine = "pirates64.exe";
    for (int i = 1; i < argc; ++i) {
        s_commandLine += ' ';
        s_commandLine += argv[i];
    }
}

LPSTR WINAPI GetCommandLineA(void) {
    return (LPSTR)s_commandLine.c_str();
}

BOOL WINAPI SetEnvironmentVariableA(LPCSTR name, LPCSTR value) {
    return (value != NULL ? setenv(name, value, 1) : unsetenv(name)) == 0;
}

void WINAPI OutputDebugStringA(LPCSTR text) {
    static const bool s_show = getenv("PIRATES64_DEBUG") != NULL;
    if (s_show) {
        fputs(text, stderr);
    }
}

INT WINAPI MulDiv(INT a, INT b, INT c) {
    if (c == 0) {
        return -1;
    }
    long long product = (long long)a * b;
    long long half = c / 2;
    return (INT)((product + ((product < 0) != (c < 0) ? -half : half)) / c);
}

BOOL WINAPI GetVersionExA(LPOSVERSIONINFOA version) {
    version->dwMajorVersion = 10;
    version->dwMinorVersion = 0;
    version->dwBuildNumber = 19045;
    version->dwPlatformId = VER_PLATFORM_WIN32_NT;
    version->szCSDVersion[0] = '\0';
    return TRUE;
}

// The game's language follows the system's, as on Windows: LANG's two letters.
LANGID WINAPI GetUserDefaultLangID(void) {
    const char* language = getenv("LC_ALL");
    if (language == NULL || language[0] == '\0') {
        language = getenv("LC_MESSAGES");
    }
    if (language == NULL || language[0] == '\0') {
        language = getenv("LANG");
    }
    if (language == NULL) {
        language = "en_US";
    }
    static const struct {
        const char* code;
        WORD primary;
        WORD sub;
    } s_languages[] = {
        {"en_GB", LANG_ENGLISH, SUBLANG_ENGLISH_UK}, {"en", LANG_ENGLISH, SUBLANG_ENGLISH_US},
        {"fr", LANG_FRENCH, SUBLANG_FRENCH},         {"de", LANG_GERMAN, SUBLANG_GERMAN},
        {"it", LANG_ITALIAN, SUBLANG_ITALIAN},       {"es", LANG_SPANISH, SUBLANG_SPANISH},
        {"pt_BR", LANG_PORTUGUESE, SUBLANG_PORTUGUESE_BRAZILIAN}, {"pt", LANG_PORTUGUESE, SUBLANG_PORTUGUESE},
        {"ja", LANG_JAPANESE, SUBLANG_DEFAULT},      {"ko", LANG_KOREAN, SUBLANG_KOREAN},
        {"zh_TW", LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL}, {"zh", LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED},
        {"pl", LANG_POLISH, SUBLANG_DEFAULT},        {"ru", LANG_RUSSIAN, SUBLANG_DEFAULT},
    };
    for (size_t i = 0; i < sizeof(s_languages) / sizeof(s_languages[0]); ++i) {
        if (strncmp(language, s_languages[i].code, strlen(s_languages[i].code)) == 0) {
            return MAKELANGID(s_languages[i].primary, s_languages[i].sub);
        }
    }
    return MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
}

// Text between the game's 8-bit strings (Windows-1252) and 16-bit ones: Latin-1 covers what the game has.
INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR in, INT inLength, LPWSTR out, INT outSize) {
    int count = inLength < 0 ? (int)strlen(in) + 1 : inLength;
    if (outSize == 0) {
        return count;
    }
    if (count > outSize) {
        count = outSize;
    }
    for (int i = 0; i < count; ++i) {
        out[i] = (WCHAR)(unsigned char)in[i];
    }
    return count;
}

INT WINAPI WideCharToMultiByte(UINT, DWORD, LPCWSTR in, INT inLength, LPSTR out, INT outSize, LPCSTR, LPBOOL used) {
    int count = 0;
    if (inLength < 0) {
        while (in[count] != 0) {
            ++count;
        }
        ++count;
    } else {
        count = inLength;
    }
    if (used != NULL) {
        *used = FALSE;
    }
    if (outSize == 0) {
        return count;
    }
    if (count > outSize) {
        count = outSize;
    }
    for (int i = 0; i < count; ++i) {
        out[i] = in[i] < 256 ? (char)in[i] : '?';
    }
    return count;
}
