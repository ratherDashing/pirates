/*
 * The part of d3dcompiler that Wine takes from libvkd3d-utils: D3DCompile2(), D3DPreprocess() and
 * D3DCreateBlob(), written here directly on libvkd3d-shader.
 *
 * libvkd3d-utils would do, but it comes as one object file together with its Direct3D 12 entry
 * points, which would drag libvkd3d and the Vulkan loader into the link for nothing. The functions
 * keep the names Wine's compiler.c (wine/d3dcompiler_43) calls them by.
 *
 * Effect profiles ("fx_2_0") do not go to vkd3d-shader, whose fx_2_0 writer cannot write sampler
 * states, pass state assignments or asm blocks: see fx_compiler.c.
 */
#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define COBJMACROS
#include "d3dx9.h"
#include "d3dcompiler.h"
#include "wine/debug.h"

#include <vkd3d_shader.h>

#include "fx_compiler.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3dcompiler);

/* ID3DBlob and ID3DXBuffer are the same interface under two names (Wine's d3dx9 casts between them
 * freely), so the d3dx buffer object serves as the blob. */
HRESULT WINAPI D3DCreateBlob(SIZE_T size, ID3DBlob **blob)
{
    return D3DXCreateBuffer(size, (ID3DXBuffer **)blob);
}

static HRESULT hresult_from_vkd3d_result(int vkd3d_result)
{
    switch (vkd3d_result)
    {
        case VKD3D_OK:
            return S_OK;
        case VKD3D_ERROR_OUT_OF_MEMORY:
            return E_OUTOFMEMORY;
        case VKD3D_ERROR_INVALID_ARGUMENT:
            return E_INVALIDARG;
        case VKD3D_ERROR_NOT_IMPLEMENTED:
            return E_NOTIMPL;
        default:
            return E_FAIL;
    }
}

/* Hands vkd3d's message string over as a blob. The engine strcpy()s error buffers, so the blob
 * includes the terminating zero. */
HRESULT d3dx_port_blob_from_string(const char *text, ID3DBlob **blob)
{
    size_t size;
    HRESULT hr;

    if (!blob)
        return S_OK;
    *blob = NULL;
    if (!text || !*text)
        return S_OK;
    size = strlen(text) + 1;
    if (SUCCEEDED(hr = D3DCreateBlob(size, blob)))
        memcpy(ID3D10Blob_GetBufferPointer(*blob), text, size);
    return hr;
}

static int open_include(const char *filename, bool local, const char *parent_data, void *context,
        struct vkd3d_shader_code *code)
{
    ID3DInclude *include = context;
    const void *data;
    UINT size;

    /* Without an include handler, #include fails (as in d3dcompiler) rather than letting vkd3d-shader
     * open files relative to the current directory. */
    if (!include)
        return VKD3D_ERROR;

    if (FAILED(ID3DInclude_Open(include, local ? D3D_INCLUDE_LOCAL : D3D_INCLUDE_SYSTEM,
            filename, parent_data, &data, &size)))
        return VKD3D_ERROR;

    code->code = data;
    code->size = size;
    return VKD3D_OK;
}

static void close_include(const struct vkd3d_shader_code *code, void *context)
{
    ID3DInclude *include = context;

    if (include)
        ID3DInclude_Close(include, code->code);
}

static void init_preprocess_info(struct vkd3d_shader_preprocess_info *info,
        const D3D_SHADER_MACRO *macros, ID3DInclude *include)
{
    const D3D_SHADER_MACRO *macro;

    memset(info, 0, sizeof(*info));
    info->type = VKD3D_SHADER_STRUCTURE_TYPE_PREPROCESS_INFO;
    /* D3D_SHADER_MACRO and struct vkd3d_shader_macro are both two string pointers. */
    info->macros = (const struct vkd3d_shader_macro *)macros;
    if (macros)
    {
        for (macro = macros; macro->Name; ++macro)
            ++info->macro_count;
    }
    info->pfn_open_include = open_include;
    info->pfn_close_include = close_include;
    info->include_context = include;
}

HRESULT WINAPI vkd3d_D3DPreprocess(const void *data, SIZE_T size, const char *filename,
        const D3D_SHADER_MACRO *macros, ID3DInclude *include,
        ID3DBlob **preprocessed_blob, ID3DBlob **messages_blob)
{
    struct vkd3d_shader_preprocess_info preprocess_info;
    struct vkd3d_shader_compile_info compile_info;
    struct vkd3d_shader_code preprocessed;
    char *messages = NULL;
    HRESULT hr;
    int ret;

    static const struct vkd3d_shader_compile_option options[] =
    {
        {VKD3D_SHADER_COMPILE_OPTION_API_VERSION, VKD3D_SHADER_API_VERSION_2_2},
    };

    if (messages_blob)
        *messages_blob = NULL;

    memset(&compile_info, 0, sizeof(compile_info));
    compile_info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
    compile_info.next = &preprocess_info;
    compile_info.source.code = data;
    compile_info.source.size = size;
    compile_info.source_type = VKD3D_SHADER_SOURCE_HLSL;
    compile_info.target_type = VKD3D_SHADER_TARGET_NONE;
    compile_info.options = options;
    compile_info.option_count = ARRAY_SIZE(options);
    compile_info.log_level = VKD3D_SHADER_LOG_INFO;
    compile_info.source_name = filename;
    init_preprocess_info(&preprocess_info, macros, include);

    ret = vkd3d_shader_preprocess(&compile_info, &preprocessed, &messages);
    if (messages)
    {
        if (*messages)
            TRACE("Preprocessor messages:\n%s", messages);
        d3dx_port_blob_from_string(messages, messages_blob);
        vkd3d_shader_free_messages(messages);
    }
    if (ret)
        return hresult_from_vkd3d_result(ret);

    if (!preprocessed_blob)
    {
        vkd3d_shader_free_shader_code(&preprocessed);
        return S_OK;
    }
    if (SUCCEEDED(hr = D3DCreateBlob(preprocessed.size, preprocessed_blob)))
        memcpy(ID3D10Blob_GetBufferPointer(*preprocessed_blob), preprocessed.code, preprocessed.size);
    vkd3d_shader_free_shader_code(&preprocessed);
    return hr;
}

/* Whether the text has the word "asm" followed by '{'. Cheap, and wrong only towards "yes" (inside
 * a comment, say), which costs a preprocessing pass and nothing else. */
static bool source_has_asm_block(const char *text, size_t size)
{
    const char *end = text + size, *p;

    for (p = text; p + 3 < end; ++p)
    {
        if (p[0] == 'a' && p[1] == 's' && p[2] == 'm' && (p == text || !(isalnum((unsigned char)p[-1]) || p[-1] == '_')))
        {
            const char *q = p + 3;

            while (q < end && isspace((unsigned char)*q))
                ++q;
            if (q < end && *q == '{')
                return true;
        }
    }
    return false;
}

HRESULT WINAPI vkd3d_D3DCompile2VKD3D(const void *data, SIZE_T data_size, const char *filename,
        const D3D_SHADER_MACRO *macros, ID3DInclude *include, const char *entry_point,
        const char *profile, UINT flags, UINT effect_flags, UINT secondary_flags,
        const void *secondary_data, SIZE_T secondary_data_size, ID3DBlob **shader_blob,
        ID3DBlob **messages_blob, unsigned int compiler_version)
{
    struct vkd3d_shader_preprocess_info preprocess_info;
    struct vkd3d_shader_hlsl_source_info hlsl_info;
    struct vkd3d_shader_compile_option options[4];
    struct vkd3d_shader_compile_info compile_info;
    struct vkd3d_shader_compile_option *option;
    struct vkd3d_shader_code byte_code;
    char *messages = NULL;
    char *blanked = NULL;
    HRESULT hr;
    int ret;

    (void)effect_flags; (void)secondary_flags; (void)secondary_data; (void)secondary_data_size;
    (void)compiler_version;

    if (messages_blob)
        *messages_blob = NULL;
    if (shader_blob)
        *shader_blob = NULL;
    if (!data || !profile)
        return E_INVALIDARG;

    if (!strncmp(profile, "fx_", 3))
    {
        if (strcmp(profile, "fx_2_0"))
        {
            FIXME("Unsupported effect profile %s.\n", debugstr_a(profile));
            return E_NOTIMPL;
        }
        return d3dx_port_compile_effect(data, data_size, filename, macros, include, flags,
                shader_blob, messages_blob);
    }

    /* The source may be an effect file, of which one function is to be compiled (the old D3DX
     * compiler took those whole). vkd3d-shader does not parse "asm { }" blocks, so when the text has
     * one it is preprocessed here and compiled with the effect-only parts blanked out. */
    if (source_has_asm_block(data, data_size))
    {
        ID3DBlob *preprocessed = NULL;

        if (FAILED(hr = vkd3d_D3DPreprocess(data, data_size, filename, macros, include, &preprocessed, messages_blob)))
            return hr;
        if (messages_blob && *messages_blob)
        {
            ID3D10Blob_Release(*messages_blob);
            *messages_blob = NULL;
        }
        data_size = ID3D10Blob_GetBufferSize(preprocessed);
        blanked = d3dx_port_blank_effect_constructs(ID3D10Blob_GetBufferPointer(preprocessed), data_size);
        ID3D10Blob_Release(preprocessed);
        data = blanked;
        macros = NULL;
        include = NULL;
    }

    memset(&compile_info, 0, sizeof(compile_info));
    compile_info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
    compile_info.next = &preprocess_info;
    compile_info.source.code = data;
    compile_info.source.size = data_size;
    compile_info.source_type = VKD3D_SHADER_SOURCE_HLSL;
    /* Shader models 1 to 3 are the legacy byte code; anything newer is a DXBC container. */
    if ((profile[0] == 'v' || profile[0] == 'p') && profile[1] == 's' && profile[2] == '_'
            && profile[3] >= '1' && profile[3] <= '3')
        compile_info.target_type = VKD3D_SHADER_TARGET_D3D_BYTECODE;
    else
        compile_info.target_type = VKD3D_SHADER_TARGET_DXBC_TPF;
    compile_info.options = options;
    compile_info.log_level = VKD3D_SHADER_LOG_INFO;
    compile_info.source_name = filename;

    option = &options[compile_info.option_count++];
    option->name = VKD3D_SHADER_COMPILE_OPTION_API_VERSION;
    option->value = VKD3D_SHADER_API_VERSION_2_2;

    if (flags & (D3DCOMPILE_PACK_MATRIX_ROW_MAJOR | D3DCOMPILE_PACK_MATRIX_COLUMN_MAJOR))
    {
        option = &options[compile_info.option_count++];
        option->name = VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_ORDER;
        option->value = (flags & D3DCOMPILE_PACK_MATRIX_ROW_MAJOR)
                ? VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_ROW_MAJOR
                : VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_COLUMN_MAJOR;
    }
    if (flags & D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY)
    {
        option = &options[compile_info.option_count++];
        option->name = VKD3D_SHADER_COMPILE_OPTION_BACKWARD_COMPATIBILITY;
        option->value = VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_MAP_SEMANTIC_NAMES;
    }

    init_preprocess_info(&preprocess_info, macros, include);
    preprocess_info.next = &hlsl_info;

    memset(&hlsl_info, 0, sizeof(hlsl_info));
    hlsl_info.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
    hlsl_info.entry_point = entry_point;
    hlsl_info.profile = profile;

    ret = vkd3d_shader_compile(&compile_info, &byte_code, &messages);
    free(blanked);
    if (messages)
    {
        if (*messages)
            TRACE("Compiler messages:\n%s", messages);
        d3dx_port_blob_from_string(messages, messages_blob);
        vkd3d_shader_free_messages(messages);
    }
    if (ret)
        return hresult_from_vkd3d_result(ret);

    if (!shader_blob)
    {
        vkd3d_shader_free_shader_code(&byte_code);
        return S_OK;
    }
    if (SUCCEEDED(hr = D3DCreateBlob(byte_code.size, shader_blob)))
        memcpy(ID3D10Blob_GetBufferPointer(*shader_blob), byte_code.code, byte_code.size);
    vkd3d_shader_free_shader_code(&byte_code);
    return hr;
}
