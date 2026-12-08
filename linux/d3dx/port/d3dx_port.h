/*
 * Force-included into every translation unit of the d3dx library (along with linux/compat/pirates_linux.h).
 *
 * Wine's d3dx9 and d3dcompiler sources call a handful of Win32 functions (file mapping, code-page
 * conversion, critical sections, resources). Nothing implements Win32 in the native build, so those
 * names are redirected here to small local functions (port/d3dx_port.c). They are renamed, rather than
 * defined under their Win32 names, so that they can never collide with another library's shim of the
 * same function at link time. The macros must be seen before <winbase.h>, which then declares the
 * renamed functions with the right prototypes.
 */
#ifndef D3DX_PORT_H
#define D3DX_PORT_H

#include <stddef.h>
#include <limits.h>

#define MultiByteToWideChar     d3dx_port_MultiByteToWideChar
#define WideCharToMultiByte     d3dx_port_WideCharToMultiByte
#define EnterCriticalSection    d3dx_port_EnterCriticalSection
#define LeaveCriticalSection    d3dx_port_LeaveCriticalSection
#define UnmapViewOfFile         d3dx_port_UnmapViewOfFile
#define FindResourceA           d3dx_port_FindResourceA
#define FindResourceW           d3dx_port_FindResourceW
#define LoadResource            d3dx_port_LoadResource
#define LockResource            d3dx_port_LockResource
#define SizeofResource          d3dx_port_SizeofResource
#define IntersectRect           d3dx_port_IntersectRect

/* The d3dcompiler entry points live in this library too (port/d3dcompiler.c); the prefix keeps them
 * apart from a libvkd3d-utils that might be linked into the same program. */
#define D3DCreateBlob           d3dx_port_D3DCreateBlob
#define D3DAssemble             d3dx_port_D3DAssemble
#define D3DCompile              d3dx_port_D3DCompile
#define D3DCompile2             d3dx_port_D3DCompile2
#define D3DPreprocess           d3dx_port_D3DPreprocess
#define D3DDisassemble          d3dx_port_D3DDisassemble

#ifdef __cplusplus
extern "C" {
#endif

/* In place of msvcrt's _recalloc(): grows an array from old_count to count elements, the new ones
 * zeroed. */
void *d3dx_port_recalloc(void *block, size_t old_count, size_t count, size_t size);

/* Reads a whole file named by a Windows-style path (backslashes, any letter case) through
 * PiratesFopen(). The buffer is malloc()ed, with one extra zero byte after the data.
 * Returns 0 on success, -1 if the file cannot be opened or read. */
int d3dx_port_read_file(const char *windows_path, void **data, unsigned int *size);
/* Writes a whole file; returns 0 on success. */
int d3dx_port_write_file(const char *windows_path, const void *data, unsigned int size);

#ifdef __cplusplus
}
#endif

#endif
