/*
 * Stand-in for Wine's wine/debug.h in the native d3dx build (not Wine code).
 *
 * The vendored Wine sources log through TRACE/WARN/FIXME/ERR. Here those go to stderr when the
 * D3DX_DEBUG environment variable asks for them, and cost one predictable branch otherwise:
 *   D3DX_DEBUG=1   ERR and FIXME
 *   D3DX_DEBUG=2   + WARN
 *   D3DX_DEBUG=3   + TRACE
 */
#ifndef __WINE_WINE_DEBUG_H
#define __WINE_WINE_DEBUG_H

#include <stdarg.h>
#include <stdio.h>
#include <windef.h>
#include <winbase.h>
#include <guiddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int d3dx_port_debug_level(void);
void d3dx_port_debug_log(const char *level, const char *function, const char *format, ...)
        __attribute__((format(printf, 3, 4)));
/* Formats into a small per-thread ring of buffers, like Wine's wine_dbg_sprintf(). */
const char *wine_dbg_sprintf(const char *format, ...) __attribute__((format(printf, 1, 2)));
const char *wine_dbgstr_an(const char *str, int n);
const char *wine_dbgstr_wn(const WCHAR *str, int n);
const char *wine_dbgstr_guid(const GUID *id);

#define __D3DX_DPRINTF(threshold, name, ...) \
    do { if (__builtin_expect(d3dx_port_debug_level() >= (threshold), 0)) \
        d3dx_port_debug_log(name, __func__, __VA_ARGS__); } while (0)

#define ERR(...)     __D3DX_DPRINTF(1, "err", __VA_ARGS__)
#define FIXME(...)   __D3DX_DPRINTF(1, "fixme", __VA_ARGS__)
#define WARN(...)    __D3DX_DPRINTF(2, "warn", __VA_ARGS__)
#define TRACE(...)   __D3DX_DPRINTF(3, "trace", __VA_ARGS__)
#define TRACE_(ch)   TRACE
#define WARN_(ch)    WARN
#define FIXME_(ch)   FIXME
#define ERR_(ch)     ERR

#define ERR_ON(ch)   (d3dx_port_debug_level() >= 1)
#define FIXME_ON(ch) (d3dx_port_debug_level() >= 1)
#define WARN_ON(ch)  (d3dx_port_debug_level() >= 2)
#define TRACE_ON(ch) (d3dx_port_debug_level() >= 3)

#define WINE_DEFAULT_DEBUG_CHANNEL(ch) struct __d3dx_unused_channel_##ch
#define WINE_DECLARE_DEBUG_CHANNEL(ch) struct __d3dx_unused_channel_##ch

#define WINE_TRACE TRACE
#define WINE_WARN WARN
#define WINE_FIXME FIXME
#define WINE_ERR ERR

static inline const char *wine_dbgstr_a(const char *s) { return wine_dbgstr_an(s, -1); }
static inline const char *wine_dbgstr_w(const WCHAR *s) { return wine_dbgstr_wn(s, -1); }
static inline const char *debugstr_an(const char *s, int n) { return wine_dbgstr_an(s, n); }
static inline const char *debugstr_wn(const WCHAR *s, int n) { return wine_dbgstr_wn(s, n); }
static inline const char *debugstr_a(const char *s) { return wine_dbgstr_an(s, -1); }
static inline const char *debugstr_w(const WCHAR *s) { return wine_dbgstr_wn(s, -1); }
static inline const char *debugstr_guid(const GUID *id) { return wine_dbgstr_guid(id); }

static inline const char *debugstr_fourcc(unsigned int cc)
{
    char text[5] = {(char)cc, (char)(cc >> 8), (char)(cc >> 16), (char)(cc >> 24), 0};
    unsigned int i;

    for (i = 0; i < 4; ++i)
        if (text[i] < 32 || text[i] > 126)
            return wine_dbg_sprintf("%#x", cc);
    return wine_dbg_sprintf("'%s'", text);
}

static inline const char *wine_dbgstr_rect(const RECT *rect)
{
    if (!rect) return "(null)";
    return wine_dbg_sprintf("(%d,%d)-(%d,%d)", (int)rect->left, (int)rect->top, (int)rect->right, (int)rect->bottom);
}

static inline const char *wine_dbgstr_longlong(ULONGLONG ll)
{
    return wine_dbg_sprintf("%llx", (unsigned long long)ll);
}

#ifdef __cplusplus
}
#endif

#endif
