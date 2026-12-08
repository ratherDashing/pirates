/*
 * The little bit of Win32 that Wine's d3dx9 sources need, on libc. See d3dx_port.h.
 */
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winuser.h>
#include "wine/debug.h"

/* ---- logging ---- */

int d3dx_port_debug_level(void)
{
    static int level = -1;

    if (level < 0)
    {
        const char *env = getenv("D3DX_DEBUG");
        level = env ? atoi(env) : 0;
        if (level < 0)
            level = 0;
    }
    return level;
}

void d3dx_port_debug_log(const char *level, const char *function, const char *format, ...)
{
    va_list args;

    /* Wine's messages are written for a 32-bit LONG "%lx" and for "%I" size modifiers. Arguments are
     * passed as they are, so on this ABI the upper half of a "%lx" value can be garbage and "%Iu"
     * prints an unsigned int: good enough for a debug log, not to be parsed. */
    fprintf(stderr, "d3dx:%s:%s ", level, function);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

static char *debug_buffer(size_t size)
{
    static __thread char buffers[8][512];
    static __thread unsigned int next;

    (void)size;
    return buffers[next++ % 8];
}

const char *wine_dbg_sprintf(const char *format, ...)
{
    char *buffer = debug_buffer(512);
    va_list args;

    va_start(args, format);
    vsnprintf(buffer, 512, format, args);
    va_end(args);
    return buffer;
}

const char *wine_dbgstr_an(const char *str, int n)
{
    char *buffer, *dst;

    if (!str)
        return "(null)";
    if (n < 0)
        n = strlen(str);
    buffer = dst = debug_buffer(512);
    *dst++ = '"';
    while (n-- > 0 && dst < buffer + 500)
    {
        unsigned char c = *str++;
        if (c == '\n') { *dst++ = '\\'; *dst++ = 'n'; }
        else if (c < 32 || c >= 127) dst += sprintf(dst, "\\x%02x", c);
        else *dst++ = c;
    }
    *dst++ = '"';
    if (n >= 0) { *dst++ = '.'; *dst++ = '.'; *dst++ = '.'; }
    *dst = 0;
    return buffer;
}

const char *wine_dbgstr_wn(const WCHAR *str, int n)
{
    char narrow[256];
    int i;

    if (!str)
        return "(null)";
    for (i = 0; i < 255 && (n < 0 ? str[i] != 0 : i < n); ++i)
        narrow[i] = str[i] < 127 ? (char)str[i] : '?';
    narrow[i] = 0;
    return wine_dbgstr_an(narrow, i);
}

const char *wine_dbgstr_guid(const GUID *id)
{
    if (!id)
        return "(null)";
    return wine_dbg_sprintf("{%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
            (unsigned int)id->Data1, id->Data2, id->Data3,
            id->Data4[0], id->Data4[1], id->Data4[2], id->Data4[3],
            id->Data4[4], id->Data4[5], id->Data4[6], id->Data4[7]);
}

/* ---- memory ---- */

void *d3dx_port_recalloc(void *block, size_t old_count, size_t count, size_t size)
{
    void *ret;

    if (size && count > (size_t)-1 / size)
        return NULL;
    if (!(ret = realloc(block, count * size)))
        return NULL;
    if (count > old_count)
        memset((char *)ret + old_count * size, 0, (count - old_count) * size);
    return ret;
}

/* ---- code pages ----
 * Only ever used on file names and on short messages. The "ANSI code page" is taken to be Latin-1:
 * every byte maps to the code unit of the same value and back, so a file name survives the
 * A -> W -> A round trip that the *FromFileA functions make, whatever its encoding really is. */

int WINAPI MultiByteToWideChar(UINT codepage, DWORD flags, const char *src, int srclen, WCHAR *dst, int dstlen)
{
    int i;

    (void)codepage; (void)flags;
    if (!src)
        return 0;
    if (srclen < 0)
        srclen = strlen(src) + 1;
    if (!dstlen)
        return srclen;
    if (!dst || dstlen < srclen)
        return 0;
    for (i = 0; i < srclen; ++i)
        dst[i] = (unsigned char)src[i];
    return srclen;
}

int WINAPI WideCharToMultiByte(UINT codepage, DWORD flags, const WCHAR *src, int srclen, char *dst, int dstlen,
        const char *default_char, BOOL *used_default)
{
    int i;

    (void)codepage; (void)flags; (void)default_char;
    if (used_default)
        *used_default = FALSE;
    if (!src)
        return 0;
    if (srclen < 0)
    {
        for (srclen = 0; src[srclen]; ++srclen)
            ;
        ++srclen;
    }
    if (!dstlen)
        return srclen;
    if (!dst || dstlen < srclen)
        return 0;
    for (i = 0; i < srclen; ++i)
        dst[i] = src[i] < 256 ? (char)src[i] : '?';
    return srclen;
}

/* ---- critical sections ----
 * Wine guards its (non-reentrant) assembler and the "main file" of the include handler with
 * statically initialised CRITICAL_SECTIONs. One recursive mutex stands in for all of them. */

static pthread_mutex_t global_lock;
static pthread_once_t global_lock_once = PTHREAD_ONCE_INIT;

static void global_lock_init(void)
{
    pthread_mutexattr_t attr;

    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&global_lock, &attr);
    pthread_mutexattr_destroy(&attr);
}

void WINAPI EnterCriticalSection(CRITICAL_SECTION *section)
{
    (void)section;
    pthread_once(&global_lock_once, global_lock_init);
    pthread_mutex_lock(&global_lock);
}

void WINAPI LeaveCriticalSection(CRITICAL_SECTION *section)
{
    (void)section;
    pthread_mutex_unlock(&global_lock);
}

/* ---- files ---- */

int d3dx_port_read_file(const char *windows_path, void **data, unsigned int *size)
{
    char *buffer = NULL;
    long length;
    FILE *file;

    *data = NULL;
    *size = 0;
    if (!(file = PiratesFopen(windows_path, "rb")))
        return -1;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET)
            || !(buffer = malloc(length + 1))
            || fread(buffer, 1, length, file) != (size_t)length)
    {
        free(buffer);
        fclose(file);
        return -1;
    }
    fclose(file);
    buffer[length] = 0;
    *data = buffer;
    *size = length;
    return 0;
}

int d3dx_port_write_file(const char *windows_path, const void *data, unsigned int size)
{
    FILE *file;
    int ret;

    if (!(file = PiratesFopen(windows_path, "wb")))
        return -1;
    ret = fwrite(data, 1, size, file) == size ? 0 : -1;
    if (fclose(file))
        ret = -1;
    return ret;
}

/* map_view_of_file() (wine/d3dx9_36/util.c) hands out a malloc()ed copy of the file. */
BOOL WINAPI UnmapViewOfFile(const void *address)
{
    free((void *)address);
    return TRUE;
}

/* ---- resources ----
 * There are no PE resources in a native program: the *FromResource functions find nothing. */

HRSRC WINAPI FindResourceA(HMODULE module, const char *name, const char *type)
{
    (void)module; (void)name; (void)type;
    return NULL;
}

HRSRC WINAPI FindResourceW(HMODULE module, const WCHAR *name, const WCHAR *type)
{
    (void)module; (void)name; (void)type;
    return NULL;
}

HGLOBAL WINAPI LoadResource(HMODULE module, HRSRC resource)
{
    (void)module; (void)resource;
    return NULL;
}

void *WINAPI LockResource(HGLOBAL handle)
{
    (void)handle;
    return NULL;
}

DWORD WINAPI SizeofResource(HMODULE module, HRSRC resource)
{
    (void)module; (void)resource;
    return 0;
}

/* ---- user32 ---- */

BOOL WINAPI IntersectRect(RECT *dst, const RECT *a, const RECT *b)
{
    RECT r;

    r.left = a->left > b->left ? a->left : b->left;
    r.top = a->top > b->top ? a->top : b->top;
    r.right = a->right < b->right ? a->right : b->right;
    r.bottom = a->bottom < b->bottom ? a->bottom : b->bottom;
    if (r.left >= r.right || r.top >= r.bottom)
    {
        memset(dst, 0, sizeof(*dst));
        return FALSE;
    }
    *dst = r;
    return TRUE;
}
