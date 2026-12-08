/* The effect (.fx) compiler: see fx_compiler.c. */
#ifndef D3DX_PORT_FX_COMPILER_H
#define D3DX_PORT_FX_COMPILER_H

#include "d3dcompiler.h"

/* Compiles the text of a Direct3D 9 effect file into an fx_2_0 effect binary, the format that
 * D3DXCreateEffect() (wine/d3dx9_36/effect.c) loads. `flags` are D3DCOMPILE_* / D3DXSHADER_* flags,
 * passed on to the HLSL compiler. On failure `messages` says why. */
HRESULT d3dx_port_compile_effect(const void *data, SIZE_T data_size, const char *filename,
        const D3D_SHADER_MACRO *macros, ID3DInclude *include, UINT flags,
        ID3DBlob **effect, ID3DBlob **messages);

/* Preprocessed effect text with the asm and technique blocks blanked out (malloc()ed, same length),
 * so that the HLSL compiler can compile a function from it. */
char *d3dx_port_blank_effect_constructs(const char *source, size_t size);

HRESULT d3dx_port_blob_from_string(const char *text, ID3DBlob **blob);

#endif
