/*
 * A compiler for Direct3D 9 effect files (.fx): text in, fx_2_0 effect binary out.
 *
 * Why this exists: Wine's d3dx9 loads effect binaries itself (wine/d3dx9_36/effect.c) but leaves
 * compiling effect text to vkd3d-shader, and vkd3d-shader's fx_2_0 writer (as of vkd3d 2.2) cannot
 * write what every real effect contains: sampler_state blocks, pass state assignments, "asm { }"
 * shader blocks. The game's effects use all three.
 *
 * What an effect file is, for this purpose: HLSL source in which
 *   - every non-static global variable is an effect "parameter", with optional semantic,
 *     < annotations > and initial value;
 *   - sampler parameters carry a list of sampler states;
 *   - shader-typed parameters can be initialised with "compile <profile> <function>()" or with an
 *     "asm { ... }" block of shader assembly;
 *   - "technique { pass { State = value; ... } }" blocks list device states to set, among them the
 *     vertex and pixel shader.
 * Only that outer structure is parsed here. Function bodies and struct definitions are skipped; HLSL
 * functions named by "compile" are compiled by vkd3d-shader from the same source text with the
 * technique and asm blocks blanked out, and asm blocks go to the assembler (Wine's, in
 * wine/d3dcompiler_43).
 *
 * The binary layout written here is the one d3dx_parse_effect() in effect.c reads; the comments on
 * the writer functions below describe it. Not supported, and reported as errors: state values
 * computed from parameters at run time (FXLC expressions such as "FogStart = fNear * 2"; a plain
 * reference "FogStart = <fNear>" is fine), arguments to compiled entry points
 * ("compile vs_1_1 VS(4)"), sampler_state blocks inside a pass, and parameters of struct type
 * (those are skipped with a warning).
 */
#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COBJMACROS
#include "d3dx9.h"
#include "d3dcompiler.h"
#include "wine/debug.h"

#include "fx_compiler.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3dx);

HRESULT WINAPI vkd3d_D3DPreprocess(const void *data, SIZE_T size, const char *filename,
        const D3D_SHADER_MACRO *macros, ID3DInclude *include,
        ID3DBlob **preprocessed_blob, ID3DBlob **messages_blob);
HRESULT WINAPI vkd3d_D3DCompile2VKD3D(const void *data, SIZE_T data_size, const char *filename,
        const D3D_SHADER_MACRO *macros, ID3DInclude *include, const char *entry_point,
        const char *profile, UINT flags, UINT effect_flags, UINT secondary_flags,
        const void *secondary_data, SIZE_T secondary_data_size, ID3DBlob **shader_blob,
        ID3DBlob **messages_blob, unsigned int compiler_version);
HRESULT WINAPI D3DAssemble(const void *data, SIZE_T datasize, const char *filename,
        const D3D_SHADER_MACRO *defines, ID3DInclude *include, UINT flags,
        ID3DBlob **shader, ID3DBlob **error_messages);

/* ---- the state table ---- */

enum fx_state_class
{
    FX_SC_LIGHTENABLE,
    FX_SC_FVF,
    FX_SC_LIGHT,
    FX_SC_MATERIAL,
    FX_SC_NPATCHMODE,
    FX_SC_PIXELSHADER,
    FX_SC_RENDERSTATE,
    FX_SC_SETSAMPLER,
    FX_SC_SAMPLERSTATE,
    FX_SC_TEXTURE,
    FX_SC_TEXTURESTAGE,
    FX_SC_TRANSFORM,
    FX_SC_VERTEXSHADER,
    FX_SC_SHADERCONST,
    FX_SC_UNKNOWN,
};

struct fx_state_info
{
    const char *name;           /* as written in effect files, compared without regard to case */
    unsigned int operation;     /* index in D3DX's state table: what the binary stores */
    enum fx_state_class class;
};

static const struct fx_state_info fx_states[] =
{
#include "fx_states.inc"
};

/* The names an effect file may use for the value of a state. The same word means different numbers
 * for different states (LINEAR is a texture filter and a fog mode), hence the groups. */
enum fx_enum_group
{
    G_NONE, G_FILL, G_SHADE, G_BLEND, G_CULL, G_CMP, G_FOG, G_STENCILOP, G_MCS, G_VBLEND, G_BLENDOP,
    G_TOP, G_TA, G_TCI, G_TTFF, G_ADDRESS, G_FILTER, G_COLORWRITE, G_WRAP, G_PATCHEDGE, G_DEGREE,
    G_LIGHTTYPE, G_DEBUGMONITOR,
};

static const struct
{
    enum fx_enum_group group;
    const char *name;
    unsigned int value;
}
fx_enum_values[] =
{
    {G_FILL, "POINT", 1}, {G_FILL, "WIREFRAME", 2}, {G_FILL, "SOLID", 3},
    {G_SHADE, "FLAT", 1}, {G_SHADE, "GOURAUD", 2}, {G_SHADE, "PHONG", 3},
    {G_BLEND, "ZERO", 1}, {G_BLEND, "ONE", 2}, {G_BLEND, "SRCCOLOR", 3}, {G_BLEND, "INVSRCCOLOR", 4},
    {G_BLEND, "SRCALPHA", 5}, {G_BLEND, "INVSRCALPHA", 6}, {G_BLEND, "DESTALPHA", 7},
    {G_BLEND, "INVDESTALPHA", 8}, {G_BLEND, "DESTCOLOR", 9}, {G_BLEND, "INVDESTCOLOR", 10},
    {G_BLEND, "SRCALPHASAT", 11}, {G_BLEND, "BOTHSRCALPHA", 12}, {G_BLEND, "BOTHINVSRCALPHA", 13},
    {G_BLEND, "BLENDFACTOR", 14}, {G_BLEND, "INVBLENDFACTOR", 15},
    {G_BLEND, "SRCCOLOR2", 16}, {G_BLEND, "INVSRCCOLOR2", 17},
    {G_CULL, "NONE", 1}, {G_CULL, "CW", 2}, {G_CULL, "CCW", 3},
    {G_CMP, "NEVER", 1}, {G_CMP, "LESS", 2}, {G_CMP, "EQUAL", 3}, {G_CMP, "LESSEQUAL", 4},
    {G_CMP, "GREATER", 5}, {G_CMP, "NOTEQUAL", 6}, {G_CMP, "GREATEREQUAL", 7}, {G_CMP, "ALWAYS", 8},
    {G_FOG, "NONE", 0}, {G_FOG, "EXP", 1}, {G_FOG, "EXP2", 2}, {G_FOG, "LINEAR", 3},
    {G_STENCILOP, "KEEP", 1}, {G_STENCILOP, "ZERO", 2}, {G_STENCILOP, "REPLACE", 3},
    {G_STENCILOP, "INCRSAT", 4}, {G_STENCILOP, "DECRSAT", 5}, {G_STENCILOP, "INVERT", 6},
    {G_STENCILOP, "INCR", 7}, {G_STENCILOP, "DECR", 8},
    {G_MCS, "MATERIAL", 0}, {G_MCS, "COLOR1", 1}, {G_MCS, "COLOR2", 2},
    {G_VBLEND, "DISABLE", 0}, {G_VBLEND, "1WEIGHTS", 1}, {G_VBLEND, "2WEIGHTS", 2},
    {G_VBLEND, "3WEIGHTS", 3}, {G_VBLEND, "TWEENING", 255}, {G_VBLEND, "0WEIGHTS", 256},
    {G_BLENDOP, "ADD", 1}, {G_BLENDOP, "SUBTRACT", 2}, {G_BLENDOP, "REVSUBTRACT", 3},
    {G_BLENDOP, "MIN", 4}, {G_BLENDOP, "MAX", 5},
    {G_TOP, "DISABLE", 1}, {G_TOP, "SELECTARG1", 2}, {G_TOP, "SELECTARG2", 3}, {G_TOP, "MODULATE", 4},
    {G_TOP, "MODULATE2X", 5}, {G_TOP, "MODULATE4X", 6}, {G_TOP, "ADD", 7}, {G_TOP, "ADDSIGNED", 8},
    {G_TOP, "ADDSIGNED2X", 9}, {G_TOP, "SUBTRACT", 10}, {G_TOP, "ADDSMOOTH", 11},
    {G_TOP, "BLENDDIFFUSEALPHA", 12}, {G_TOP, "BLENDTEXTUREALPHA", 13}, {G_TOP, "BLENDFACTORALPHA", 14},
    {G_TOP, "BLENDTEXTUREALPHAPM", 15}, {G_TOP, "BLENDCURRENTALPHA", 16}, {G_TOP, "PREMODULATE", 17},
    {G_TOP, "MODULATEALPHA_ADDCOLOR", 18}, {G_TOP, "MODULATECOLOR_ADDALPHA", 19},
    {G_TOP, "MODULATEINVALPHA_ADDCOLOR", 20}, {G_TOP, "MODULATEINVCOLOR_ADDALPHA", 21},
    {G_TOP, "BUMPENVMAP", 22}, {G_TOP, "BUMPENVMAPLUMINANCE", 23}, {G_TOP, "DOTPRODUCT3", 24},
    {G_TOP, "MULTIPLYADD", 25}, {G_TOP, "LERP", 26},
    {G_TA, "DIFFUSE", 0}, {G_TA, "CURRENT", 1}, {G_TA, "TEXTURE", 2}, {G_TA, "TFACTOR", 3},
    {G_TA, "SPECULAR", 4}, {G_TA, "TEMP", 5}, {G_TA, "CONSTANT", 6},
    {G_TA, "COMPLEMENT", 0x10}, {G_TA, "ALPHAREPLICATE", 0x20},
    {G_TCI, "PASSTHRU", 0}, {G_TCI, "CAMERASPACENORMAL", 0x10000},
    {G_TCI, "CAMERASPACEPOSITION", 0x20000}, {G_TCI, "CAMERASPACEREFLECTIONVECTOR", 0x30000},
    {G_TCI, "SPHEREMAP", 0x40000},
    {G_TTFF, "DISABLE", 0}, {G_TTFF, "COUNT1", 1}, {G_TTFF, "COUNT2", 2}, {G_TTFF, "COUNT3", 3},
    {G_TTFF, "COUNT4", 4}, {G_TTFF, "PROJECTED", 256},
    {G_ADDRESS, "WRAP", 1}, {G_ADDRESS, "MIRROR", 2}, {G_ADDRESS, "CLAMP", 3},
    {G_ADDRESS, "BORDER", 4}, {G_ADDRESS, "MIRRORONCE", 5},
    {G_FILTER, "NONE", 0}, {G_FILTER, "POINT", 1}, {G_FILTER, "LINEAR", 2},
    {G_FILTER, "ANISOTROPIC", 3}, {G_FILTER, "PYRAMIDALQUAD", 6}, {G_FILTER, "GAUSSIANQUAD", 7},
    {G_FILTER, "CONVOLUTIONMONO", 8},
    {G_COLORWRITE, "RED", 1}, {G_COLORWRITE, "GREEN", 2}, {G_COLORWRITE, "BLUE", 4},
    {G_COLORWRITE, "ALPHA", 8},
    {G_WRAP, "COORD0", 1}, {G_WRAP, "COORD1", 2}, {G_WRAP, "COORD2", 4}, {G_WRAP, "COORD3", 8},
    {G_WRAP, "U", 1}, {G_WRAP, "V", 2}, {G_WRAP, "W", 4},
    {G_PATCHEDGE, "DISCRETE", 0}, {G_PATCHEDGE, "CONTINUOUS", 1},
    {G_DEGREE, "LINEAR", 1}, {G_DEGREE, "QUADRATIC", 2}, {G_DEGREE, "CUBIC", 3},
    {G_DEGREE, "QUINTIC", 5},
    {G_LIGHTTYPE, "POINT", 1}, {G_LIGHTTYPE, "SPOT", 2}, {G_LIGHTTYPE, "DIRECTIONAL", 3},
    {G_DEBUGMONITOR, "ENABLE", 0}, {G_DEBUGMONITOR, "DISABLE", 1},
};

/* States whose value is not a plain integer or boolean: an enumeration, or a float (stored as its
 * bit pattern, which is how SetRenderState() and friends take floats). */
static const struct
{
    const char *state;
    enum fx_enum_group group;
    bool is_float;
}
fx_state_values[] =
{
    {"FILLMODE", G_FILL}, {"SHADEMODE", G_SHADE},
    {"SRCBLEND", G_BLEND}, {"DESTBLEND", G_BLEND}, {"SRCBLENDALPHA", G_BLEND}, {"DESTBLENDALPHA", G_BLEND},
    {"CULLMODE", G_CULL},
    {"ZFUNC", G_CMP}, {"ALPHAFUNC", G_CMP}, {"STENCILFUNC", G_CMP}, {"CCW_STENCILFUNC", G_CMP},
    {"FOGTABLEMODE", G_FOG}, {"FOGVERTEXMODE", G_FOG},
    {"STENCILFAIL", G_STENCILOP}, {"STENCILZFAIL", G_STENCILOP}, {"STENCILPASS", G_STENCILOP},
    {"CCW_STENCILFAIL", G_STENCILOP}, {"CCW_STENCILZFAIL", G_STENCILOP}, {"CCW_STENCILPASS", G_STENCILOP},
    {"DIFFUSEMATERIALSOURCE", G_MCS}, {"SPECULARMATERIALSOURCE", G_MCS},
    {"AMBIENTMATERIALSOURCE", G_MCS}, {"EMISSIVEMATERIALSOURCE", G_MCS},
    {"VERTEXBLEND", G_VBLEND},
    {"BLENDOP", G_BLENDOP}, {"BLENDOPALPHA", G_BLENDOP},
    {"COLOROP", G_TOP}, {"ALPHAOP", G_TOP},
    {"COLORARG0", G_TA}, {"COLORARG1", G_TA}, {"COLORARG2", G_TA},
    {"ALPHAARG0", G_TA}, {"ALPHAARG1", G_TA}, {"ALPHAARG2", G_TA}, {"RESULTARG", G_TA},
    {"TEXCOORDINDEX", G_TCI}, {"TEXTURETRANSFORMFLAGS", G_TTFF},
    {"ADDRESSU", G_ADDRESS}, {"ADDRESSV", G_ADDRESS}, {"ADDRESSW", G_ADDRESS},
    {"MAGFILTER", G_FILTER}, {"MINFILTER", G_FILTER}, {"MIPFILTER", G_FILTER},
    {"COLORWRITEENABLE", G_COLORWRITE}, {"COLORWRITEENABLE1", G_COLORWRITE},
    {"COLORWRITEENABLE2", G_COLORWRITE}, {"COLORWRITEENABLE3", G_COLORWRITE},
    {"WRAP0", G_WRAP}, {"WRAP1", G_WRAP}, {"WRAP2", G_WRAP}, {"WRAP3", G_WRAP}, {"WRAP4", G_WRAP},
    {"WRAP5", G_WRAP}, {"WRAP6", G_WRAP}, {"WRAP7", G_WRAP}, {"WRAP8", G_WRAP}, {"WRAP9", G_WRAP},
    {"WRAP10", G_WRAP}, {"WRAP11", G_WRAP}, {"WRAP12", G_WRAP}, {"WRAP13", G_WRAP}, {"WRAP14", G_WRAP},
    {"WRAP15", G_WRAP},
    {"PATCHEDGESTYLE", G_PATCHEDGE}, {"POSITIONDEGREE", G_DEGREE}, {"NORMALDEGREE", G_DEGREE},
    {"DEBUGMONITORTOKEN", G_DEBUGMONITOR},
    {"LIGHTTYPE", G_LIGHTTYPE},
    {"FOGSTART", G_NONE, true}, {"FOGEND", G_NONE, true}, {"FOGDENSITY", G_NONE, true},
    {"POINTSIZE", G_NONE, true}, {"POINTSIZE_MIN", G_NONE, true}, {"POINTSIZE_MAX", G_NONE, true},
    {"POINTSCALE_A", G_NONE, true}, {"POINTSCALE_B", G_NONE, true}, {"POINTSCALE_C", G_NONE, true},
    {"TWEENFACTOR", G_NONE, true}, {"SLOPESCALEDEPTHBIAS", G_NONE, true}, {"DEPTHBIAS", G_NONE, true},
    {"MINTESSELLATIONLEVEL", G_NONE, true}, {"MAXTESSELLATIONLEVEL", G_NONE, true},
    {"ADAPTIVETESS_X", G_NONE, true}, {"ADAPTIVETESS_Y", G_NONE, true},
    {"ADAPTIVETESS_Z", G_NONE, true}, {"ADAPTIVETESS_W", G_NONE, true},
    {"BUMPENVMAT00", G_NONE, true}, {"BUMPENVMAT01", G_NONE, true},
    {"BUMPENVMAT10", G_NONE, true}, {"BUMPENVMAT11", G_NONE, true},
    {"BUMPENVLSCALE", G_NONE, true}, {"BUMPENVLOFFSET", G_NONE, true},
    {"MIPMAPLODBIAS", G_NONE, true}, {"NPATCHMODE", G_NONE, true},
    {"MATERIALPOWER", G_NONE, true},
    {"LIGHTRANGE", G_NONE, true}, {"LIGHTFALLOFF", G_NONE, true}, {"LIGHTATTENUATION0", G_NONE, true},
    {"LIGHTATTENUATION1", G_NONE, true}, {"LIGHTATTENUATION2", G_NONE, true},
    {"LIGHTTHETA", G_NONE, true}, {"LIGHTPHI", G_NONE, true},
};

/* ---- growable byte buffers ---- */

struct buffer
{
    uint8_t *data;
    size_t size, capacity;
};

static void buffer_put(struct buffer *buffer, const void *data, size_t size)
{
    if (buffer->size + size > buffer->capacity)
    {
        buffer->capacity = (buffer->size + size) * 2 + 256;
        if (!(buffer->data = realloc(buffer->data, buffer->capacity)))
            abort();
    }
    if (data)
        memcpy(buffer->data + buffer->size, data, size);
    else
        memset(buffer->data + buffer->size, 0, size);
    buffer->size += size;
}

static void buffer_put_u32(struct buffer *buffer, uint32_t value)
{
    buffer_put(buffer, &value, sizeof(value));
}

static void buffer_align(struct buffer *buffer)
{
    static const uint8_t zeroes[4];

    if (buffer->size & 3)
        buffer_put(buffer, zeroes, 4 - (buffer->size & 3));
}

static void buffer_put_buffer(struct buffer *buffer, const struct buffer *other)
{
    buffer_put(buffer, other->data, other->size);
}

/* ---- tokens ---- */

enum token_type
{
    T_EOF,
    T_IDENT,
    T_NUMBER,
    T_STRING,   /* text is the contents, without the quotes */
    T_ASM,      /* an "asm { ... }" block; text is what is between the braces */
    T_PUNCT,    /* one character */
};

struct token
{
    enum token_type type;
    const char *text;
    unsigned int length;
    unsigned int line;
    const char *file;       /* points into the source; file_length characters */
    unsigned int file_length;
    size_t start, end;      /* offsets of the whole token in the source */
};

/* Something whose bytes are produced after parsing: a shader to compile or assemble. */
enum blob_kind
{
    BLOB_BYTES,
    BLOB_COMPILE,
    BLOB_ASM,
};

struct blob
{
    enum blob_kind kind;
    void *bytes;                /* BLOB_BYTES */
    unsigned int size;
    char *profile, *entry;      /* BLOB_COMPILE */
    const struct token *source; /* BLOB_ASM: the asm token; BLOB_COMPILE: the "compile" token */
};

/* An entry of the binary's object-data section: the bytes of object `id`. */
struct object_data
{
    unsigned int id;
    struct blob blob;
};

/* An entry of the binary's resource section: data for one state of a pass or of a sampler. */
struct resource
{
    uint32_t technique, index, element, state, usage;
    struct blob blob;
};

struct parameter
{
    char *name;
    D3DXPARAMETER_TYPE type;
    D3DXPARAMETER_CLASS class;
    unsigned int rows, columns, elements;
};

struct range
{
    size_t start, end;
};

struct fx_compiler
{
    const char *source;
    size_t source_size;
    const char *filename;
    UINT flags;

    struct token *tokens;
    unsigned int token_count, token_capacity;
    unsigned int position;      /* the next token */

    struct buffer messages;
    bool failed;

    struct parameter *parameters;
    unsigned int parameter_count;

    /* The pieces of the binary. */
    struct buffer data;         /* names, type definitions, values; what offsets point into */
    struct buffer parameter_records;
    struct buffer technique_records;
    unsigned int technique_count;
    unsigned int object_count;
    unsigned int shader_count;

    struct object_data *objects;
    unsigned int object_data_count;
    struct resource *resources;
    unsigned int resource_count;

    /* Parts of the source that the HLSL compiler must not see. */
    struct range *blanks;
    unsigned int blank_count;
    char *hlsl_source;
};

/* ---- messages ---- */

static void fx_message(struct fx_compiler *fx, const struct token *token, bool error, const char *format, ...)
{
    char text[512], line[768];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    if (token && token->file)
        snprintf(line, sizeof(line), "%.*s(%u): %s: %s\n", (int)token->file_length, token->file,
                token->line, error ? "error" : "warning", text);
    else
        snprintf(line, sizeof(line), "%s(%u): %s: %s\n", fx->filename ? fx->filename : "effect",
                token ? token->line : 0, error ? "error" : "warning", text);
    buffer_put(&fx->messages, line, strlen(line));
    if (error)
        fx->failed = true;
}

static void fx_append_messages(struct fx_compiler *fx, ID3DBlob *blob)
{
    const char *text;
    size_t length;

    if (!blob)
        return;
    text = ID3D10Blob_GetBufferPointer(blob);
    length = strnlen(text, ID3D10Blob_GetBufferSize(blob));
    buffer_put(&fx->messages, text, length);
    if (length && text[length - 1] != '\n')
        buffer_put(&fx->messages, "\n", 1);
    ID3D10Blob_Release(blob);
}

/* ---- tokenizer ---- */

static struct token *fx_add_token(struct fx_compiler *fx)
{
    if (fx->token_count == fx->token_capacity)
    {
        fx->token_capacity = fx->token_capacity * 2 + 256;
        if (!(fx->tokens = realloc(fx->tokens, fx->token_capacity * sizeof(*fx->tokens))))
            abort();
    }
    memset(&fx->tokens[fx->token_count], 0, sizeof(*fx->tokens));
    return &fx->tokens[fx->token_count++];
}

static bool is_ident_start(char c)
{
    return isalpha((unsigned char)c) || c == '_';
}

static bool is_ident_char(char c)
{
    return isalnum((unsigned char)c) || c == '_';
}

static bool token_is(const struct token *token, const char *text)
{
    return token->type == T_IDENT && token->length == strlen(text) && !strncasecmp(token->text, text, token->length);
}

static bool token_is_punct(const struct token *token, char c)
{
    return token->type == T_PUNCT && token->text[0] == c;
}

static void fx_tokenize(struct fx_compiler *fx)
{
    const char *s = fx->source, *end = fx->source + fx->source_size, *file = NULL;
    unsigned int line = 1, file_length = 0;
    bool line_start = true;
    struct token *token;

    while (s < end)
    {
        const char *start = s;
        char c = *s;

        if (c == '\n')
        {
            ++line;
            ++s;
            line_start = true;
            continue;
        }
        if (isspace((unsigned char)c))
        {
            ++s;
            continue;
        }
        if (c == '/' && s + 1 < end && s[1] == '/')
        {
            while (s < end && *s != '\n')
                ++s;
            continue;
        }
        if (c == '/' && s + 1 < end && s[1] == '*')
        {
            for (s += 2; s < end && !(s[0] == '*' && s + 1 < end && s[1] == '/'); ++s)
            {
                if (*s == '\n')
                    ++line;
            }
            s = s + 2 < end ? s + 2 : end;
            continue;
        }
        if (c == '#' && line_start)
        {
            /* What the preprocessor leaves behind: #line <number> "<file>" (and #pragma). The line
             * directive names the line that follows it. */
            const char *p = s + 1;

            while (p < end && (*p == ' ' || *p == '\t'))
                ++p;
            if (end - p > 4 && !strncmp(p, "line", 4))
            {
                p += 4;
                line = strtoul(p, (char **)&p, 10) - 1;
                while (p < end && (*p == ' ' || *p == '\t'))
                    ++p;
                if (p < end && *p == '"')
                {
                    file = ++p;
                    while (p < end && *p != '"' && *p != '\n')
                        ++p;
                    file_length = p - file;
                }
            }
            while (s < end && *s != '\n')
                ++s;
            continue;
        }
        line_start = false;

        token = fx_add_token(fx);
        token->line = line;
        token->file = file;
        token->file_length = file_length;
        token->start = start - fx->source;

        if (is_ident_start(c))
        {
            while (s < end && is_ident_char(*s))
                ++s;
            token->type = T_IDENT;
            token->text = start;
            token->length = s - start;

            if (token_is(token, "asm"))
            {
                const char *p = s;

                while (p < end && isspace((unsigned char)*p))
                    ++p;
                if (p < end && *p == '{')
                {
                    /* Shader assembly has no braces of its own. Its text is not HLSL tokens (a ';'
                     * starts a comment there), so the block is taken whole. */
                    const char *body = ++p;

                    while (p < end && *p != '}')
                        ++p;
                    token->type = T_ASM;
                    token->text = body;
                    token->length = p - body;
                    for (s = start; s < p; ++s)
                    {
                        if (*s == '\n')
                            ++line;
                    }
                    s = p < end ? p + 1 : end;
                }
            }
        }
        else if (isdigit((unsigned char)c) || (c == '.' && s + 1 < end && isdigit((unsigned char)s[1])))
        {
            /* Also takes forms like "1WEIGHTS", which is how effect files spell that value. */
            while (s < end && (is_ident_char(*s) || *s == '.'
                    || ((*s == '+' || *s == '-') && (s[-1] == 'e' || s[-1] == 'E')
                    && !(start[0] == '0' && (start[1] == 'x' || start[1] == 'X')))))
                ++s;
            token->type = T_NUMBER;
            token->text = start;
            token->length = s - start;
        }
        else if (c == '"')
        {
            ++s;
            while (s < end && *s != '"')
            {
                if (*s == '\\' && s + 1 < end)
                    ++s;
                if (*s == '\n')
                    ++line;
                ++s;
            }
            token->type = T_STRING;
            token->text = start + 1;
            token->length = s - (start + 1);
            if (s < end)
                ++s;
        }
        else
        {
            token->type = T_PUNCT;
            token->text = start;
            token->length = 1;
            ++s;
        }
        token->end = s - fx->source;
    }

    token = fx_add_token(fx);
    token->type = T_EOF;
    token->line = line;
    token->file = file;
    token->file_length = file_length;
    token->start = token->end = fx->source_size;
    token->text = "";
}

static const struct token *fx_peek(struct fx_compiler *fx)
{
    return &fx->tokens[fx->position];
}

static const struct token *fx_peek_ahead(struct fx_compiler *fx, unsigned int count)
{
    unsigned int index = fx->position + count;

    return &fx->tokens[index < fx->token_count ? index : fx->token_count - 1];
}

static const struct token *fx_next(struct fx_compiler *fx)
{
    const struct token *token = &fx->tokens[fx->position];

    if (token->type != T_EOF)
        ++fx->position;
    return token;
}

static bool fx_accept(struct fx_compiler *fx, char c)
{
    if (token_is_punct(fx_peek(fx), c))
    {
        fx_next(fx);
        return true;
    }
    return false;
}

static bool fx_expect(struct fx_compiler *fx, char c)
{
    const struct token *token = fx_peek(fx);

    if (fx_accept(fx, c))
        return true;
    if (!fx->failed)
        fx_message(fx, token, true, "syntax error: expected '%c' before '%.*s'", c,
                (int)(token->length > 40 ? 40 : token->length), token->text);
    fx->failed = true;
    return false;
}

static char *token_string(const struct token *token)
{
    char *string = malloc(token->length + 1);

    memcpy(string, token->text, token->length);
    string[token->length] = 0;
    return string;
}

/* Skips a bracketed group; the opening bracket is the next token. */
static void fx_skip_group(struct fx_compiler *fx, char open, char close)
{
    unsigned int depth = 0;
    const struct token *token;

    do
    {
        token = fx_next(fx);
        if (token_is_punct(token, open))
            ++depth;
        else if (token_is_punct(token, close))
            --depth;
    } while (depth && token->type != T_EOF);
}

static void fx_blank(struct fx_compiler *fx, size_t start, size_t end)
{
    fx->blanks = realloc(fx->blanks, (fx->blank_count + 1) * sizeof(*fx->blanks));
    fx->blanks[fx->blank_count].start = start;
    fx->blanks[fx->blank_count].end = end;
    ++fx->blank_count;
}

/* ---- constant expressions ---- */

static bool parse_number(const struct token *token, double *value, bool *is_float)
{
    char text[64], *end;

    if (token->length >= sizeof(text))
        return false;
    memcpy(text, token->text, token->length);
    text[token->length] = 0;

    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
    {
        *value = strtoull(text, &end, 16);
        *is_float = false;
    }
    else if (strpbrk(text, ".eE") || (token->length && strchr("fFhH", text[token->length - 1])))
    {
        *value = strtod(text, &end);
        *is_float = true;
        if (*end && strchr("fFhHlL", *end))
            ++end;
    }
    else
    {
        *value = strtoull(text, &end, 10);
        *is_float = false;
    }
    while (*end && strchr("uUlL", *end))
        ++end;
    return !*end;
}

static bool lookup_enum(enum fx_enum_group group, const struct token *token, double *value)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(fx_enum_values); ++i)
    {
        if (fx_enum_values[i].group == group && strlen(fx_enum_values[i].name) == token->length
                && !strncasecmp(fx_enum_values[i].name, token->text, token->length))
        {
            *value = fx_enum_values[i].value;
            return true;
        }
    }
    return false;
}

struct constant
{
    double value;
    bool is_float;
};

static bool fx_parse_constant(struct fx_compiler *fx, enum fx_enum_group group, struct constant *result);

static bool fx_parse_primary(struct fx_compiler *fx, enum fx_enum_group group, struct constant *result)
{
    const struct token *token = fx_next(fx);

    result->value = 0.0;
    result->is_float = false;

    if (token_is_punct(token, '-'))
    {
        if (!fx_parse_primary(fx, group, result))
            return false;
        result->value = -result->value;
        return true;
    }
    if (token_is_punct(token, '+'))
        return fx_parse_primary(fx, group, result);
    if (token_is_punct(token, '~') || token_is_punct(token, '!'))
    {
        bool invert = token->text[0] == '~';

        if (!fx_parse_primary(fx, group, result))
            return false;
        result->value = invert ? (double)(uint32_t)~(uint32_t)(int64_t)result->value : !result->value;
        result->is_float = false;
        return true;
    }
    if (token_is_punct(token, '('))
    {
        /* A cast "(float)x" or "(int)x" is accepted and ignored. */
        if (fx_peek(fx)->type == T_IDENT && token_is_punct(fx_peek_ahead(fx, 1), ')')
                && (token_is(fx_peek(fx), "float") || token_is(fx_peek(fx), "int")
                || token_is(fx_peek(fx), "dword") || token_is(fx_peek(fx), "bool")))
        {
            fx_next(fx);
            fx_next(fx);
            return fx_parse_primary(fx, group, result);
        }
        return fx_parse_constant(fx, group, result) && fx_expect(fx, ')');
    }
    if (token->type == T_NUMBER)
    {
        /* "1WEIGHTS" and the like arrive from the preprocessor as a number and a word. */
        if (fx_peek(fx)->type == T_IDENT && token->length + fx_peek(fx)->length < 32)
        {
            const struct token *word = fx_peek(fx);
            struct token joined = *token;
            char text[32];

            memcpy(text, token->text, token->length);
            memcpy(text + token->length, word->text, word->length);
            joined.type = T_IDENT;
            joined.text = text;
            joined.length = token->length + word->length;
            if (lookup_enum(group, &joined, &result->value))
            {
                fx_next(fx);
                return true;
            }
        }
        if (parse_number(token, &result->value, &result->is_float))
            return true;
        /* "1WEIGHTS" and the like. */
        if (lookup_enum(group, token, &result->value))
            return true;
        fx_message(fx, token, true, "malformed number '%.*s'", (int)token->length, token->text);
        return false;
    }
    if (token->type == T_IDENT)
    {
        if (token_is(token, "true"))
        {
            result->value = 1.0;
            return true;
        }
        if (token_is(token, "false") || token_is(token, "null"))
            return true;
        if (lookup_enum(group, token, &result->value))
            return true;
        fx_message(fx, token, true, "'%.*s' is not a constant here (state values computed from "
                "parameters are not supported; a plain <parameter> reference is)",
                (int)token->length, token->text);
        return false;
    }
    fx_message(fx, token, true, "syntax error: unexpected '%.*s' in a constant expression",
            (int)token->length, token->text);
    return false;
}

static bool fx_parse_constant(struct fx_compiler *fx, enum fx_enum_group group, struct constant *result)
{
    /* Left to right without precedence between | + - * /: enough for flag combinations
     * ("RED | GREEN | BLUE") and the odd "1.0 / 3.0". Mixed-precedence arithmetic should be
     * parenthesised, and effect files in practice do not have any. */
    if (!fx_parse_primary(fx, group, result))
        return false;

    for (;;)
    {
        const struct token *token = fx_peek(fx);
        struct constant right;
        char op;

        if (token->type != T_PUNCT || !strchr("|+-*/", token->text[0]))
            return true;
        op = token->text[0];
        fx_next(fx);
        if (!fx_parse_primary(fx, group, &right))
            return false;
        switch (op)
        {
            case '|':
                result->value = (double)((uint32_t)(int64_t)result->value | (uint32_t)(int64_t)right.value);
                break;
            case '+': result->value += right.value; break;
            case '-': result->value -= right.value; break;
            case '*': result->value *= right.value; break;
            case '/':
                if (!result->is_float && !right.is_float)
                    result->value = right.value ? (double)((int64_t)result->value / (int64_t)right.value) : 0.0;
                else
                    result->value /= right.value;
                break;
        }
        if (op != '|')
            result->is_float |= right.is_float;
    }
}

/* ---- types ---- */

struct fx_type
{
    D3DXPARAMETER_TYPE type;
    D3DXPARAMETER_CLASS class;
    unsigned int rows, columns;
};

static bool is_numeric_type(D3DXPARAMETER_TYPE type)
{
    return type == D3DXPT_BOOL || type == D3DXPT_INT || type == D3DXPT_FLOAT;
}

static bool is_sampler_type(D3DXPARAMETER_TYPE type)
{
    return type == D3DXPT_SAMPLER || type == D3DXPT_SAMPLER1D || type == D3DXPT_SAMPLER2D
            || type == D3DXPT_SAMPLER3D || type == D3DXPT_SAMPLERCUBE;
}

static bool is_texture_type(D3DXPARAMETER_TYPE type)
{
    return type == D3DXPT_TEXTURE || type == D3DXPT_TEXTURE1D || type == D3DXPT_TEXTURE2D
            || type == D3DXPT_TEXTURE3D || type == D3DXPT_TEXTURECUBE;
}

static bool is_shader_type(D3DXPARAMETER_TYPE type)
{
    return type == D3DXPT_VERTEXSHADER || type == D3DXPT_PIXELSHADER;
}

static bool parse_type_name(const struct token *token, struct fx_type *type)
{
    static const struct
    {
        const char *name;
        D3DXPARAMETER_TYPE type;
    }
    object_types[] =
    {
        {"string", D3DXPT_STRING},
        {"texture", D3DXPT_TEXTURE}, {"texture1D", D3DXPT_TEXTURE1D}, {"texture2D", D3DXPT_TEXTURE2D},
        {"texture3D", D3DXPT_TEXTURE3D}, {"textureCUBE", D3DXPT_TEXTURECUBE},
        {"sampler", D3DXPT_SAMPLER}, {"sampler1D", D3DXPT_SAMPLER1D}, {"sampler2D", D3DXPT_SAMPLER2D},
        {"sampler3D", D3DXPT_SAMPLER3D}, {"samplerCUBE", D3DXPT_SAMPLERCUBE},
        {"pixelshader", D3DXPT_PIXELSHADER}, {"vertexshader", D3DXPT_VERTEXSHADER},
    },
    base_types[] =
    {
        {"float", D3DXPT_FLOAT}, {"half", D3DXPT_FLOAT}, {"double", D3DXPT_FLOAT},
        {"int", D3DXPT_INT}, {"uint", D3DXPT_INT}, {"dword", D3DXPT_INT}, {"bool", D3DXPT_BOOL},
    };
    const char *rest;
    unsigned int i;

    if (token->type != T_IDENT)
        return false;

    memset(type, 0, sizeof(*type));
    for (i = 0; i < ARRAY_SIZE(object_types); ++i)
    {
        if (token_is(token, object_types[i].name))
        {
            type->type = object_types[i].type;
            type->class = D3DXPC_OBJECT;
            return true;
        }
    }
    if (token_is(token, "vector"))
    {
        type->type = D3DXPT_FLOAT;
        type->class = D3DXPC_VECTOR;
        type->rows = 1;
        type->columns = 4;
        return true;
    }
    if (token_is(token, "matrix"))
    {
        type->type = D3DXPT_FLOAT;
        type->class = D3DXPC_MATRIX_ROWS;
        type->rows = type->columns = 4;
        return true;
    }

    for (i = 0; i < ARRAY_SIZE(base_types); ++i)
    {
        size_t length = strlen(base_types[i].name);

        if (token->length < length || strncmp(token->text, base_types[i].name, length))
            continue;
        rest = token->text + length;
        type->type = base_types[i].type;
        if (token->length == length)
        {
            type->class = D3DXPC_SCALAR;
            type->rows = type->columns = 1;
            return true;
        }
        if (token->length == length + 1 && rest[0] >= '1' && rest[0] <= '4')
        {
            type->class = D3DXPC_VECTOR;
            type->rows = 1;
            type->columns = rest[0] - '0';
            return true;
        }
        if (token->length == length + 3 && rest[0] >= '1' && rest[0] <= '4' && rest[1] == 'x'
                && rest[2] >= '1' && rest[2] <= '4')
        {
            type->class = D3DXPC_MATRIX_ROWS;
            type->rows = rest[0] - '0';
            type->columns = rest[2] - '0';
            return true;
        }
    }
    return false;
}

/* ---- writing the data area ----
 *
 * The data area holds names, type definitions and values, referred to by offset.
 *   name:  u32 size (with the terminating zero), the characters, padding to 4 bytes.
 *          Offset 0 is a name of size 0, standing for "no name".
 *   type definition:  u32 type, class, name offset, semantic offset, element count, then
 *          vectors: columns, rows;  scalars and matrices: rows, columns;  objects: nothing.
 *   value: numbers: the 4-byte values, row by row, element after element;
 *          strings, textures, shaders: u32 object id for each element;
 *          samplers: u32 state count, then the states.
 *   state: u32 operation, index, type definition offset, value offset.
 */

static uint32_t fx_put_name(struct fx_compiler *fx, const char *name, size_t length)
{
    uint32_t offset;

    if (!name)
        return 0;
    buffer_align(&fx->data);
    offset = fx->data.size;
    buffer_put_u32(&fx->data, length + 1);
    buffer_put(&fx->data, name, length);
    buffer_put(&fx->data, "", 1);
    buffer_align(&fx->data);
    return offset;
}

static uint32_t fx_put_typedef(struct fx_compiler *fx, const struct fx_type *type, const char *name,
        size_t name_length, const char *semantic, size_t semantic_length, unsigned int elements)
{
    uint32_t name_offset = fx_put_name(fx, name, name_length);
    uint32_t semantic_offset = fx_put_name(fx, semantic, semantic_length);
    uint32_t offset = fx->data.size;

    buffer_put_u32(&fx->data, type->type);
    buffer_put_u32(&fx->data, type->class);
    buffer_put_u32(&fx->data, name_offset);
    buffer_put_u32(&fx->data, semantic_offset);
    buffer_put_u32(&fx->data, elements);
    switch (type->class)
    {
        case D3DXPC_VECTOR:
            buffer_put_u32(&fx->data, type->columns);
            buffer_put_u32(&fx->data, type->rows);
            break;
        case D3DXPC_SCALAR:
        case D3DXPC_MATRIX_ROWS:
        case D3DXPC_MATRIX_COLUMNS:
            buffer_put_u32(&fx->data, type->rows);
            buffer_put_u32(&fx->data, type->columns);
            break;
        default:
            break;
    }
    return offset;
}

static uint32_t fx_new_object(struct fx_compiler *fx)
{
    return fx->object_count++;
}

static struct blob *fx_add_object_data(struct fx_compiler *fx, unsigned int id)
{
    struct object_data *object;

    fx->objects = realloc(fx->objects, (fx->object_data_count + 1) * sizeof(*fx->objects));
    object = &fx->objects[fx->object_data_count++];
    memset(object, 0, sizeof(*object));
    object->id = id;
    return &object->blob;
}

static struct blob *fx_add_resource(struct fx_compiler *fx, uint32_t technique, uint32_t index,
        uint32_t element, uint32_t state, uint32_t usage)
{
    struct resource *resource;

    fx->resources = realloc(fx->resources, (fx->resource_count + 1) * sizeof(*fx->resources));
    resource = &fx->resources[fx->resource_count++];
    memset(resource, 0, sizeof(*resource));
    resource->technique = technique;
    resource->index = index;
    resource->element = element;
    resource->state = state;
    resource->usage = usage;
    return &resource->blob;
}

static void blob_set_string(struct blob *blob, const char *text, size_t length)
{
    blob->kind = BLOB_BYTES;
    blob->bytes = calloc(1, length + 1);
    memcpy(blob->bytes, text, length);
    blob->size = length + 1;
}

/* Stores a number the way a parameter or state of numeric type `type` holds it. */
static uint32_t convert_constant(const struct constant *constant, D3DXPARAMETER_TYPE type)
{
    union
    {
        float f;
        uint32_t u;
    } bits;

    switch (type)
    {
        case D3DXPT_FLOAT:
            bits.f = constant->value;
            return bits.u;
        case D3DXPT_BOOL:
            return constant->value != 0.0;
        default:
            return (uint32_t)(int64_t)constant->value;
    }
}

/* ---- parsing: values ---- */

/* An initialiser of numbers, flattened: "1.0", "{1, 2, 3}", "float4(1, 2, 3, 4)", nested freely. */
static bool fx_parse_number_list(struct fx_compiler *fx, enum fx_enum_group group,
        struct constant *values, unsigned int capacity, unsigned int *count)
{
    const struct token *token = fx_peek(fx);
    struct fx_type type;
    char close = 0;

    if (token_is_punct(token, '{'))
        close = '}';
    else if (token->type == T_IDENT && token_is_punct(fx_peek_ahead(fx, 1), '(') && parse_type_name(token, &type))
    {
        fx_next(fx);
        close = ')';
    }

    if (!close)
    {
        struct constant value;

        if (!fx_parse_constant(fx, group, &value))
            return false;
        if (*count < capacity)
            values[*count] = value;
        ++*count;
        return true;
    }

    fx_next(fx);
    while (!fx_accept(fx, close))
    {
        if (fx_peek(fx)->type == T_EOF)
            return fx_expect(fx, close);
        if (!fx_parse_number_list(fx, group, values, capacity, count))
            return false;
        if (!token_is_punct(fx_peek(fx), close) && !fx_expect(fx, ','))
            return false;
    }
    return true;
}

static struct parameter *fx_find_parameter(struct fx_compiler *fx, const struct token *token)
{
    unsigned int i;

    if (token->type != T_IDENT)
        return NULL;
    for (i = 0; i < fx->parameter_count; ++i)
    {
        if (strlen(fx->parameters[i].name) == token->length
                && !strncmp(fx->parameters[i].name, token->text, token->length))
            return &fx->parameters[i];
    }
    return NULL;
}

/* "compile <profile> <function>()" or an asm block, into `blob`. Returns false if neither is next. */
static bool fx_parse_shader_source(struct fx_compiler *fx, struct blob *blob, bool *ok)
{
    const struct token *token = fx_peek(fx);

    *ok = true;
    if (token->type == T_ASM)
    {
        fx_next(fx);
        blob->kind = BLOB_ASM;
        blob->source = token;
        return true;
    }
    if (token_is(token, "compile") && fx_peek_ahead(fx, 1)->type == T_IDENT
            && fx_peek_ahead(fx, 2)->type == T_IDENT)
    {
        fx_next(fx);
        blob->kind = BLOB_COMPILE;
        blob->source = token;
        blob->profile = token_string(fx_next(fx));
        blob->entry = token_string(fx_next(fx));
        if (!fx_expect(fx, '('))
            *ok = false;
        else if (!fx_accept(fx, ')'))
        {
            fx_message(fx, token, true, "arguments to the compiled entry point '%s' are not supported",
                    blob->entry);
            *ok = false;
        }
        return true;
    }
    return false;
}

static const struct fx_state_info *fx_find_state(const struct token *token, bool in_sampler)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(fx_states); ++i)
    {
        /* sampler_state blocks take the sampler states and Texture; passes take everything but the
         * sampler states (those are set through Sampler[n] = <sampler>). */
        if (in_sampler ? fx_states[i].class != FX_SC_SAMPLERSTATE && fx_states[i].class != FX_SC_TEXTURE
                : fx_states[i].class == FX_SC_SAMPLERSTATE)
            continue;
        if (strlen(fx_states[i].name) == token->length
                && !strncasecmp(fx_states[i].name, token->text, token->length))
            return &fx_states[i];
    }
    return NULL;
}

static void fx_state_value_kind(const struct fx_state_info *state, enum fx_enum_group *group, bool *is_float)
{
    unsigned int i;

    *group = G_NONE;
    *is_float = false;
    for (i = 0; i < ARRAY_SIZE(fx_state_values); ++i)
    {
        if (!strcasecmp(fx_state_values[i].state, state->name))
        {
            *group = fx_state_values[i].group;
            *is_float = fx_state_values[i].is_float;
            return;
        }
    }
}

/* Where a state lives, for the resource records that refer back to it. */
struct state_location
{
    uint32_t technique;     /* ~0u for the states of a sampler parameter */
    uint32_t index;         /* pass index, or the sampler's parameter index */
    uint32_t element;
};

/* One "Name[index] = value;" of a pass or sampler_state block. Appends the state record to
 * `records`. */
static bool fx_parse_state(struct fx_compiler *fx, bool in_sampler, const struct state_location *location,
        unsigned int state_index, struct buffer *records)
{
    const struct token *name = fx_next(fx), *token;
    uint32_t type_offset, value_offset, index = 0;
    const struct fx_state_info *state;
    struct parameter *referenced = NULL;
    const struct token *reference = NULL;
    enum fx_enum_group group;
    struct blob shader = {0};
    struct fx_type type;
    bool is_float, ok;

    if (name->type != T_IDENT)
    {
        fx_message(fx, name, true, "syntax error: unexpected '%.*s', expected a state name",
                (int)name->length, name->text);
        return false;
    }
    if (!(state = fx_find_state(name, in_sampler)))
    {
        fx_message(fx, name, true, "unknown %s state '%.*s'", in_sampler ? "sampler" : "pass",
                (int)name->length, name->text);
        return false;
    }
    fx_state_value_kind(state, &group, &is_float);

    if (fx_accept(fx, '['))
    {
        struct constant constant;

        if (!fx_parse_constant(fx, G_NONE, &constant) || !fx_expect(fx, ']'))
            return false;
        index = constant.value;
    }
    if (!fx_expect(fx, '='))
        return false;

    /* A reference to a parameter: <name>, (name), or the bare name. */
    token = fx_peek(fx);
    if ((token_is_punct(token, '<') && token_is_punct(fx_peek_ahead(fx, 2), '>'))
            || (token_is_punct(token, '(') && token_is_punct(fx_peek_ahead(fx, 2), ')')
            && fx_find_parameter(fx, fx_peek_ahead(fx, 1))))
    {
        reference = fx_peek_ahead(fx, 1);
        fx_next(fx);
        fx_next(fx);
        fx_next(fx);
    }
    else if (fx_find_parameter(fx, token) && token_is_punct(fx_peek_ahead(fx, 1), ';'))
    {
        reference = fx_next(fx);
    }

    memset(&type, 0, sizeof(type));
    if (reference)
    {
        if (!(referenced = fx_find_parameter(fx, reference)))
        {
            fx_message(fx, reference, true, "undeclared parameter '%.*s'", (int)reference->length, reference->text);
            return false;
        }

        /* The state's own (unused) value has the type the state takes; the name of the parameter
         * goes into a resource record with usage 1. States that hold an object get an object id
         * for that record; for the others the loader uses the scratch object 0. */
        value_offset = fx->data.size;
        switch (state->class)
        {
            case FX_SC_VERTEXSHADER:
            case FX_SC_PIXELSHADER:
            case FX_SC_TEXTURE:
                type.type = state->class == FX_SC_TEXTURE ? D3DXPT_TEXTURE
                        : state->class == FX_SC_VERTEXSHADER ? D3DXPT_VERTEXSHADER : D3DXPT_PIXELSHADER;
                type.class = D3DXPC_OBJECT;
                buffer_put_u32(&fx->data, fx_new_object(fx));
                break;
            case FX_SC_SETSAMPLER:
                type.type = D3DXPT_SAMPLER;
                type.class = D3DXPC_OBJECT;
                buffer_put_u32(&fx->data, 0); /* a sampler with no states */
                break;
            default:
                type.type = is_numeric_type(referenced->type) ? referenced->type : D3DXPT_INT;
                type.class = referenced->class == D3DXPC_OBJECT ? D3DXPC_SCALAR : referenced->class;
                type.rows = referenced->rows ? referenced->rows : 1;
                type.columns = referenced->columns ? referenced->columns : 1;
                buffer_put(&fx->data, NULL, 4 * type.rows * type.columns);
                break;
        }
        blob_set_string(fx_add_resource(fx, location->technique, location->index, location->element,
                state_index, 1), reference->text, reference->length);
    }
    else if (fx_parse_shader_source(fx, &shader, &ok))
    {
        if (!ok)
            return false;
        if (state->class != FX_SC_VERTEXSHADER && state->class != FX_SC_PIXELSHADER)
        {
            fx_message(fx, name, true, "a shader cannot be assigned to state '%s'", state->name);
            return false;
        }
        type.type = state->class == FX_SC_VERTEXSHADER ? D3DXPT_VERTEXSHADER : D3DXPT_PIXELSHADER;
        type.class = D3DXPC_OBJECT;
        value_offset = fx->data.size;
        buffer_put_u32(&fx->data, fx_new_object(fx));
        *fx_add_resource(fx, location->technique, location->index, location->element, state_index, 0) = shader;
        ++fx->shader_count;
    }
    else if (token_is(token, "sampler_state"))
    {
        fx_message(fx, token, true, "sampler_state blocks inside a pass are not supported; "
                "declare a sampler and assign it with Sampler[n] = <name>");
        return false;
    }
    else
    {
        struct constant values[16];
        unsigned int count = 0, wanted, i;

        if (!fx_parse_number_list(fx, group, values, ARRAY_SIZE(values), &count))
            return false;

        switch (state->class)
        {
            case FX_SC_VERTEXSHADER:
            case FX_SC_PIXELSHADER:
            case FX_SC_TEXTURE:
            case FX_SC_SETSAMPLER:
                /* Only NULL can be written as a constant for these: an integer zero. */
                if (count != 1 || values[0].value != 0.0)
                {
                    fx_message(fx, name, true, "invalid value for state '%s'", state->name);
                    return false;
                }
                if (state->class == FX_SC_SETSAMPLER)
                {
                    type.type = D3DXPT_SAMPLER;
                    type.class = D3DXPC_OBJECT;
                    value_offset = fx->data.size;
                    buffer_put_u32(&fx->data, 0);
                    goto write_record;
                }
                wanted = 1;
                type.type = D3DXPT_INT;
                break;

            case FX_SC_MATERIAL:
            case FX_SC_LIGHT:
                /* Colours are four floats, positions and directions three; the rest are scalars. */
                if (group != G_NONE)
                    wanted = 1, type.type = D3DXPT_INT;
                else if (is_float)
                    wanted = 1, type.type = D3DXPT_FLOAT;
                else
                    wanted = !strcasecmp(state->name, "LightPosition")
                            || !strcasecmp(state->name, "LightDirection") ? 3 : 4, type.type = D3DXPT_FLOAT;
                break;

            case FX_SC_TRANSFORM:
                wanted = 16;
                type.type = D3DXPT_FLOAT;
                break;

            case FX_SC_SHADERCONST:
                wanted = count > ARRAY_SIZE(values) ? ARRAY_SIZE(values) : count;
                type.type = D3DXPT_FLOAT;
                break;

            default:
                wanted = 1;
                type.type = is_float ? D3DXPT_FLOAT : D3DXPT_INT;
                break;
        }

        if (count > ARRAY_SIZE(values))
            count = ARRAY_SIZE(values);
        /* A single number fills a vector; missing components are zero. */
        if (count == 1)
        {
            for (i = 1; i < wanted; ++i)
                values[i] = values[0];
            count = wanted;
        }
        for (i = count; i < wanted; ++i)
            memset(&values[i], 0, sizeof(values[i]));

        if (wanted == 1)
        {
            type.class = D3DXPC_SCALAR;
            type.rows = type.columns = 1;
        }
        else if (wanted <= 4)
        {
            type.class = D3DXPC_VECTOR;
            type.rows = 1;
            type.columns = wanted;
        }
        else
        {
            type.class = D3DXPC_MATRIX_ROWS;
            type.rows = (wanted + 3) / 4;
            type.columns = 4;
        }

        value_offset = fx->data.size;
        for (i = 0; i < type.rows * type.columns; ++i)
        {
            struct constant zero = {0};
            buffer_put_u32(&fx->data, convert_constant(i < wanted ? &values[i] : &zero, type.type));
        }
    }

write_record:
    if (!fx_expect(fx, ';'))
        return false;

    type_offset = fx_put_typedef(fx, &type, state->name, strlen(state->name), NULL, 0, 0);
    buffer_put_u32(records, state->operation);
    buffer_put_u32(records, index);
    buffer_put_u32(records, type_offset);
    buffer_put_u32(records, value_offset);
    return true;
}

/* ---- parsing: declarations ---- */

struct declaration
{
    struct fx_type type;
    const struct token *name;
    const struct token *semantic;
    unsigned int elements;      /* 0 if not an array */
    uint32_t type_offset, value_offset;
};

static bool fx_parse_annotations(struct fx_compiler *fx, struct buffer *records, unsigned int *count);

/* The part of a variable declaration after its name: array size, semantic, annotations and initial
 * value. Writes the type definition and the value into the data area. `parameter_index` is the index
 * the parameter will have, or ~0u for an annotation. */
static bool fx_parse_declarator(struct fx_compiler *fx, struct declaration *decl, uint32_t parameter_index,
        struct buffer *annotations, unsigned int *annotation_count)
{
    unsigned int element_count, component_count, i;
    const struct token *token;
    uint32_t *object_ids = NULL;
    struct constant *values = NULL;
    unsigned int value_count = 0;
    struct buffer sampler_states = {0};
    unsigned int sampler_state_count = 0;
    bool have_sampler_states = false;

    decl->elements = 0;
    decl->semantic = NULL;

    if (fx_accept(fx, '['))
    {
        struct constant size;

        if (!fx_parse_constant(fx, G_NONE, &size) || !fx_expect(fx, ']'))
            return false;
        decl->elements = size.value;
        if (!decl->elements || decl->elements > 65536)
        {
            fx_message(fx, decl->name, true, "invalid array size");
            return false;
        }
        if (token_is_punct(fx_peek(fx), '['))
        {
            fx_message(fx, decl->name, true, "multi-dimensional arrays are not supported");
            return false;
        }
    }
    element_count = decl->elements ? decl->elements : 1;

    while (fx_accept(fx, ':'))
    {
        token = fx_next(fx);
        if (token_is(token, "register") || token_is(token, "packoffset"))
            fx_skip_group(fx, '(', ')');
        else if (token->type == T_IDENT)
            decl->semantic = token;
        else
        {
            fx_message(fx, token, true, "syntax error: expected a semantic");
            return false;
        }
    }

    if (token_is_punct(fx_peek(fx), '<'))
    {
        if (!annotations)
        {
            fx_message(fx, fx_peek(fx), true, "syntax error: unexpected '<'");
            return false;
        }
        if (!fx_parse_annotations(fx, annotations, annotation_count))
            return false;
    }

    if (decl->type.class == D3DXPC_OBJECT)
    {
        object_ids = calloc(element_count, sizeof(*object_ids));
        if (!is_sampler_type(decl->type.type))
        {
            for (i = 0; i < element_count; ++i)
                object_ids[i] = fx_new_object(fx);
        }
    }
    else
    {
        component_count = decl->type.rows * decl->type.columns * element_count;
        values = calloc(component_count, sizeof(*values));
    }

    if (fx_accept(fx, '='))
    {
        token = fx_peek(fx);

        if (is_numeric_type(decl->type.type))
        {
            component_count = decl->type.rows * decl->type.columns * element_count;
            if (!fx_parse_number_list(fx, G_NONE, values, component_count, &value_count))
                goto fail;
            if (value_count == 1)
            {
                for (i = 1; i < component_count; ++i)
                    values[i] = values[0];
            }
        }
        else if (decl->type.type == D3DXPT_STRING)
        {
            if (token->type != T_STRING || decl->elements)
            {
                fx_message(fx, token, true, "syntax error: expected a string");
                goto fail;
            }
            fx_next(fx);
            blob_set_string(fx_add_object_data(fx, object_ids[0]), token->text, token->length);
        }
        else if (is_shader_type(decl->type.type))
        {
            struct blob shader = {0};
            bool ok;

            if (decl->elements)
            {
                fx_message(fx, token, true, "initialised arrays of shaders are not supported");
                goto fail;
            }
            if (fx_parse_shader_source(fx, &shader, &ok))
            {
                if (!ok)
                    goto fail;
                *fx_add_object_data(fx, object_ids[0]) = shader;
                ++fx->shader_count;
            }
            else if (token_is(token, "null"))
            {
                fx_next(fx);
            }
            else
            {
                fx_message(fx, token, true, "syntax error: expected 'compile', 'asm' or NULL");
                goto fail;
            }
        }
        else if (is_sampler_type(decl->type.type))
        {
            struct state_location location = {~0u, parameter_index, ~0u};

            if (!token_is(token, "sampler_state") || decl->elements || parameter_index == ~0u)
            {
                fx_message(fx, token, true, "unsupported sampler initialiser");
                goto fail;
            }
            fx_next(fx);
            if (!fx_expect(fx, '{'))
                goto fail;
            while (!fx_accept(fx, '}'))
            {
                if (fx_accept(fx, ';'))
                    continue;
                if (!fx_parse_state(fx, true, &location, sampler_state_count, &sampler_states))
                    goto fail;
                ++sampler_state_count;
            }
            have_sampler_states = true;
        }
        else
        {
            fx_message(fx, token, true, "initialisers are not supported for this type");
            goto fail;
        }
    }
    (void)have_sampler_states;

    decl->type_offset = fx_put_typedef(fx, &decl->type, decl->name->text, decl->name->length,
            decl->semantic ? decl->semantic->text : NULL, decl->semantic ? decl->semantic->length : 0,
            decl->elements);

    decl->value_offset = fx->data.size;
    if (is_sampler_type(decl->type.type))
    {
        for (i = 0; i < element_count; ++i)
        {
            buffer_put_u32(&fx->data, sampler_state_count);
            buffer_put_buffer(&fx->data, &sampler_states);
        }
    }
    else if (decl->type.class == D3DXPC_OBJECT)
    {
        for (i = 0; i < element_count; ++i)
            buffer_put_u32(&fx->data, object_ids[i]);
    }
    else
    {
        for (i = 0; i < component_count; ++i)
            buffer_put_u32(&fx->data, convert_constant(&values[i], decl->type.type));
    }

    free(sampler_states.data);
    free(object_ids);
    free(values);
    return true;

fail:
    free(sampler_states.data);
    free(object_ids);
    free(values);
    return false;
}

/* "< type name = value; ... >": the annotations of a parameter, technique or pass. Each becomes a
 * (type definition offset, value offset) pair in `records`. */
static bool fx_parse_annotations(struct fx_compiler *fx, struct buffer *records, unsigned int *count)
{
    if (!fx_expect(fx, '<'))
        return false;

    while (!fx_accept(fx, '>'))
    {
        struct declaration decl = {0};
        const struct token *token = fx_next(fx);

        if (token_is_punct(token, ';'))
            continue;
        if (!parse_type_name(token, &decl.type))
        {
            fx_message(fx, token, true, "syntax error: unexpected '%.*s' in annotations",
                    (int)(token->length > 40 ? 40 : token->length), token->text);
            return false;
        }
        decl.name = fx_next(fx);
        if (decl.name->type != T_IDENT)
        {
            fx_message(fx, decl.name, true, "syntax error: expected an annotation name");
            return false;
        }
        if (!fx_parse_declarator(fx, &decl, ~0u, NULL, NULL) || !fx_expect(fx, ';'))
            return false;
        buffer_put_u32(records, decl.type_offset);
        buffer_put_u32(records, decl.value_offset);
        ++*count;
    }
    return true;
}

/* technique [name] [< annotations >] { pass [name] [< annotations >] { states } ... }
 *
 * Record: u32 name offset, annotation count, pass count, the annotations, then for each pass:
 * u32 name offset, annotation count, state count, the annotations, the states. */
static bool fx_parse_technique(struct fx_compiler *fx)
{
    struct buffer annotations = {0}, passes = {0};
    unsigned int annotation_count = 0, pass_count = 0;
    const struct token *name = NULL, *token;
    bool ret = false;

    if (fx_peek(fx)->type == T_IDENT)
        name = fx_next(fx);
    if (token_is_punct(fx_peek(fx), '<') && !fx_parse_annotations(fx, &annotations, &annotation_count))
        goto done;
    if (!fx_expect(fx, '{'))
        goto done;

    while (!fx_accept(fx, '}'))
    {
        struct state_location location = {fx->technique_count, pass_count, 0};
        struct buffer pass_annotations = {0}, states = {0};
        unsigned int pass_annotation_count = 0, state_count = 0;
        const struct token *pass_name = NULL;
        bool ok = true;

        token = fx_next(fx);
        if (!token_is(token, "pass"))
        {
            fx_message(fx, token, true, "syntax error: unexpected '%.*s', expected 'pass'",
                    (int)(token->length > 40 ? 40 : token->length), token->text);
            goto done;
        }
        if (fx_peek(fx)->type == T_IDENT)
            pass_name = fx_next(fx);
        if (token_is_punct(fx_peek(fx), '<'))
            ok = fx_parse_annotations(fx, &pass_annotations, &pass_annotation_count);
        ok = ok && fx_expect(fx, '{');
        while (ok && !fx_accept(fx, '}'))
        {
            if (fx_accept(fx, ';'))
                continue;
            if ((ok = fx_parse_state(fx, false, &location, state_count, &states)))
                ++state_count;
        }
        if (ok)
        {
            buffer_put_u32(&passes, pass_name ? fx_put_name(fx, pass_name->text, pass_name->length) : 0);
            buffer_put_u32(&passes, pass_annotation_count);
            buffer_put_u32(&passes, state_count);
            buffer_put_buffer(&passes, &pass_annotations);
            buffer_put_buffer(&passes, &states);
            ++pass_count;
        }
        free(pass_annotations.data);
        free(states.data);
        if (!ok)
            goto done;
    }

    buffer_put_u32(&fx->technique_records, name ? fx_put_name(fx, name->text, name->length) : 0);
    buffer_put_u32(&fx->technique_records, annotation_count);
    buffer_put_u32(&fx->technique_records, pass_count);
    buffer_put_buffer(&fx->technique_records, &annotations);
    buffer_put_buffer(&fx->technique_records, &passes);
    ++fx->technique_count;
    ret = true;

done:
    free(annotations.data);
    free(passes.data);
    return ret;
}

/* One global declaration that is not a technique: a function or struct (skipped) or variables
 * (which become parameters).
 *
 * Parameter record: u32 type definition offset, value offset, flags, annotation count, then the
 * annotations. */
static bool fx_parse_global(struct fx_compiler *fx)
{
    bool is_static = false, column_major = false, is_shared = false;
    const struct token *token, *type_token, *start = fx_peek(fx);
    struct fx_type type;
    bool known_type;

    token = fx_peek(fx);
    if (token_is(token, "struct") && fx_peek_ahead(fx, 1)->type == T_IDENT
            && token_is_punct(fx_peek_ahead(fx, 2), '{'))
    {
        /* A struct definition. Variables declared along with it would be of struct type. */
        fx_next(fx);
        fx_next(fx);
        fx_skip_group(fx, '{', '}');
        while (fx_peek(fx)->type != T_EOF && !fx_accept(fx, ';'))
            fx_next(fx);
        return true;
    }
    if (token_is(token, "typedef"))
    {
        while (fx_peek(fx)->type != T_EOF && !fx_accept(fx, ';'))
            fx_next(fx);
        return true;
    }

    for (;; fx_next(fx))
    {
        token = fx_peek(fx);
        if (token->type != T_IDENT)
            break;
        if (!strncmp(token->text, "static", 6) && token->length == 6)
            is_static = true;
        else if (!strncmp(token->text, "column_major", 12) && token->length == 12)
            column_major = true;
        else if (!strncmp(token->text, "shared", 6) && token->length == 6)
            is_shared = true;
        else if (!(token->length == 6 && (!strncmp(token->text, "extern", 6) || !strncmp(token->text, "inline", 6)))
                && !(token->length == 7 && !strncmp(token->text, "uniform", 7))
                && !(token->length == 5 && !strncmp(token->text, "const", 5))
                && !(token->length == 8 && !strncmp(token->text, "volatile", 8))
                && !(token->length == 9 && !strncmp(token->text, "row_major", 9)))
            break;
    }

    type_token = fx_next(fx);
    if (type_token->type != T_IDENT)
    {
        fx_message(fx, type_token, true, "syntax error: unexpected '%.*s'",
                (int)(type_token->length > 40 ? 40 : type_token->length), type_token->text);
        return false;
    }
    known_type = parse_type_name(type_token, &type);
    if (known_type && column_major && type.class == D3DXPC_MATRIX_ROWS)
        type.class = D3DXPC_MATRIX_COLUMNS;
    /* vector<float, 4>, matrix<float, 4, 4>: taken as the plain vector / matrix they usually are. */
    if (token_is_punct(fx_peek(fx), '<') && (token_is(type_token, "vector") || token_is(type_token, "matrix")))
        fx_skip_group(fx, '<', '>');

    token = fx_peek(fx);
    if (token->type != T_IDENT)
    {
        fx_message(fx, token, true, "syntax error: unexpected '%.*s' after '%.*s'",
                (int)(token->length > 40 ? 40 : token->length), token->text,
                (int)type_token->length, type_token->text);
        return false;
    }

    if (token_is_punct(fx_peek_ahead(fx, 1), '('))
    {
        /* A function: skip the parameter list, an optional return semantic, and the body. */
        fx_next(fx);
        fx_skip_group(fx, '(', ')');
        while (fx_peek(fx)->type != T_EOF && !token_is_punct(fx_peek(fx), '{') && !token_is_punct(fx_peek(fx), ';'))
            fx_next(fx);
        if (token_is_punct(fx_peek(fx), '{'))
            fx_skip_group(fx, '{', '}');
        else
            fx_next(fx);
        return true;
    }

    if (is_static || !known_type)
    {
        /* Not a parameter (static), or one this compiler cannot describe (struct type). Skip the
         * declaration, minding any braces in an initialiser. */
        if (!is_static)
            fx_message(fx, type_token, false, "variable '%.*s' of type '%.*s' is not made an effect parameter",
                    (int)token->length, token->text, (int)type_token->length, type_token->text);
        while (fx_peek(fx)->type != T_EOF && !token_is_punct(fx_peek(fx), ';'))
        {
            if (token_is_punct(fx_peek(fx), '{'))
                fx_skip_group(fx, '{', '}');
            else
                fx_next(fx);
        }
        fx_next(fx);
        return true;
    }

    do
    {
        struct buffer annotations = {0};
        unsigned int annotation_count = 0;
        struct declaration decl = {0};
        struct parameter *parameter;
        const struct token *equals;
        bool ok;

        decl.type = type;
        decl.name = fx_next(fx);
        if (decl.name->type != T_IDENT)
        {
            fx_message(fx, decl.name, true, "syntax error: expected a variable name");
            return false;
        }

        /* An asm initialiser has to go before the HLSL compiler sees the source: it is not HLSL.
         * Note where the '=' is; the declarator parser consumes the block. */
        ok = fx_parse_declarator(fx, &decl, fx->parameter_count, &annotations, &annotation_count);
        if (ok)
        {
            for (equals = decl.name; equals < fx_peek(fx); ++equals)
            {
                if (token_is_punct(equals, '=') && equals[1].type == T_ASM)
                    fx_blank(fx, equals->start, equals[1].end);
            }

            buffer_put_u32(&fx->parameter_records, decl.type_offset);
            buffer_put_u32(&fx->parameter_records, decl.value_offset);
            buffer_put_u32(&fx->parameter_records, is_shared ? D3DX_PARAMETER_SHARED : 0);
            buffer_put_u32(&fx->parameter_records, annotation_count);
            buffer_put_buffer(&fx->parameter_records, &annotations);

            fx->parameters = realloc(fx->parameters, (fx->parameter_count + 1) * sizeof(*fx->parameters));
            parameter = &fx->parameters[fx->parameter_count++];
            parameter->name = token_string(decl.name);
            parameter->type = type.type;
            parameter->class = type.class;
            parameter->rows = type.rows;
            parameter->columns = type.columns;
            parameter->elements = decl.elements;
        }
        free(annotations.data);
        if (!ok)
            return false;
    } while (fx_accept(fx, ','));

    (void)start;
    return fx_expect(fx, ';');
}

static bool fx_parse(struct fx_compiler *fx)
{
    while (fx_peek(fx)->type != T_EOF)
    {
        const struct token *token = fx_peek(fx);

        if (fx_accept(fx, ';'))
            continue;
        if (token_is(token, "technique"))
        {
            fx_next(fx);
            if (!fx_parse_technique(fx))
                return false;
            /* The HLSL compiler has no use for technique blocks (and vkd3d-shader does not accept
             * everything that may be in one). */
            fx_blank(fx, token->start, fx->tokens[fx->position - 1].end);
            continue;
        }
        if (!fx_parse_global(fx))
            return false;
    }
    return !fx->failed;
}

/* ---- shaders ---- */

/* The source as the HLSL compiler gets it: technique blocks and asm initialisers replaced by blanks,
 * line structure intact so that its messages name the right lines. */
static void fx_make_hlsl_source(struct fx_compiler *fx)
{
    unsigned int i;
    size_t j;

    fx->hlsl_source = malloc(fx->source_size + 1);
    memcpy(fx->hlsl_source, fx->source, fx->source_size);
    fx->hlsl_source[fx->source_size] = 0;
    for (i = 0; i < fx->blank_count; ++i)
    {
        for (j = fx->blanks[i].start; j < fx->blanks[i].end && j < fx->source_size; ++j)
        {
            if (fx->hlsl_source[j] != '\n')
                fx->hlsl_source[j] = ' ';
        }
    }
}

static void blob_take(struct blob *blob, ID3DBlob *code)
{
    blob->kind = BLOB_BYTES;
    blob->size = ID3D10Blob_GetBufferSize(code);
    blob->bytes = malloc(blob->size);
    memcpy(blob->bytes, ID3D10Blob_GetBufferPointer(code), blob->size);
    ID3D10Blob_Release(code);
}

static bool fx_resolve_blob(struct fx_compiler *fx, struct blob *blob)
{
    ID3DBlob *code = NULL, *messages = NULL;
    HRESULT hr;

    switch (blob->kind)
    {
        case BLOB_BYTES:
            return true;

        case BLOB_COMPILE:
        {
            unsigned int i;

            /* The same entry point is often used by several passes: compile it once. */
            for (i = 0; i < fx->resource_count; ++i)
            {
                const struct blob *other = &fx->resources[i].blob;

                if (other != blob && other->kind == BLOB_BYTES && other->entry && other->profile
                        && !strcmp(other->entry, blob->entry) && !strcmp(other->profile, blob->profile))
                {
                    blob->kind = BLOB_BYTES;
                    blob->size = other->size;
                    blob->bytes = malloc(other->size);
                    memcpy(blob->bytes, other->bytes, other->size);
                    return true;
                }
            }

            if (!fx->hlsl_source)
                fx_make_hlsl_source(fx);
            /* The source is preprocessed already; its #line directives carry the file names. Effects
             * of this vintage rely on the lenient old compiler, hence the compatibility flag. */
            hr = vkd3d_D3DCompile2VKD3D(fx->hlsl_source, fx->source_size, fx->filename, NULL, NULL,
                    blob->entry, blob->profile, fx->flags | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY,
                    0, 0, NULL, 0, &code, &messages, 43);
            fx_append_messages(fx, messages);
            if (FAILED(hr) || !code)
            {
                fx_message(fx, blob->source, true, "failed to compile '%s' for %s", blob->entry, blob->profile);
                if (code)
                    ID3D10Blob_Release(code);
                return false;
            }
            blob_take(blob, code);
            return true;
        }

        case BLOB_ASM:
        {
            /* Blank lines in front put the assembler's line numbers in terms of the effect file. */
            unsigned int lines = blob->source->line ? blob->source->line - 1 : 0;
            size_t size = lines + blob->source->length;
            char *text = malloc(size + 1);

            memset(text, '\n', lines);
            memcpy(text + lines, blob->source->text, blob->source->length);
            text[size] = 0;
            hr = D3DAssemble(text, size, fx->filename, NULL, NULL, 0, &code, &messages);
            free(text);
            fx_append_messages(fx, messages);
            if (FAILED(hr) || !code)
            {
                fx_message(fx, blob->source, true, "failed to assemble the asm block");
                if (code)
                    ID3D10Blob_Release(code);
                return false;
            }
            blob_take(blob, code);
            return true;
        }
    }
    return false;
}

/* ---- the whole thing ----
 *
 * The binary:
 *   u32 0xfeff0901, u32 offset of the tables (counted from after these two words)
 *   the data area
 *   the tables:  u32 parameter count, technique count, shader count, object count
 *                the parameter records, the technique records
 *                u32 object data count, resource count
 *                object data:  u32 object id, u32 size, the bytes, padding to 4 bytes
 *                resources:    u32 technique, index, element, state, usage, u32 size, bytes, padding
 */
static HRESULT fx_write(struct fx_compiler *fx, ID3DBlob **effect)
{
    struct buffer out = {0};
    unsigned int i;
    HRESULT hr;

    for (i = 0; i < fx->object_data_count; ++i)
    {
        if (!fx_resolve_blob(fx, &fx->objects[i].blob))
            return E_FAIL;
    }
    for (i = 0; i < fx->resource_count; ++i)
    {
        if (!fx_resolve_blob(fx, &fx->resources[i].blob))
            return E_FAIL;
    }

    buffer_align(&fx->data);
    buffer_put_u32(&out, 0xfeff0901);
    buffer_put_u32(&out, fx->data.size);
    buffer_put_buffer(&out, &fx->data);

    buffer_put_u32(&out, fx->parameter_count);
    buffer_put_u32(&out, fx->technique_count);
    buffer_put_u32(&out, fx->shader_count);
    buffer_put_u32(&out, fx->object_count);
    buffer_put_buffer(&out, &fx->parameter_records);
    buffer_put_buffer(&out, &fx->technique_records);

    buffer_put_u32(&out, fx->object_data_count);
    buffer_put_u32(&out, fx->resource_count);
    for (i = 0; i < fx->object_data_count; ++i)
    {
        buffer_put_u32(&out, fx->objects[i].id);
        buffer_put_u32(&out, fx->objects[i].blob.size);
        buffer_put(&out, fx->objects[i].blob.bytes, fx->objects[i].blob.size);
        buffer_align(&out);
    }
    for (i = 0; i < fx->resource_count; ++i)
    {
        const struct resource *resource = &fx->resources[i];

        buffer_put_u32(&out, resource->technique);
        buffer_put_u32(&out, resource->index);
        buffer_put_u32(&out, resource->element);
        buffer_put_u32(&out, resource->state);
        buffer_put_u32(&out, resource->usage);
        buffer_put_u32(&out, resource->blob.size);
        buffer_put(&out, resource->blob.bytes, resource->blob.size);
        buffer_align(&out);
    }

    if (SUCCEEDED(hr = D3DCreateBlob(out.size, effect)))
        memcpy(ID3D10Blob_GetBufferPointer(*effect), out.data, out.size);
    free(out.data);
    return hr;
}

/* Effect text with what is not HLSL blanked out: asm blocks (with the '=' in front of them) and
 * technique blocks. This is for compiling a function of an effect file with D3DXCompileShader(),
 * which the engine and tools do; the old compiler accepted the whole file, vkd3d-shader stops at
 * "asm". `source` is preprocessed text. Returns a malloc()ed string of the same length. */
char *d3dx_port_blank_effect_constructs(const char *source, size_t size)
{
    struct fx_compiler fx = {0};
    unsigned int i, depth = 0;

    fx.source = source;
    fx.source_size = size;
    fx_tokenize(&fx);

    for (i = 0; i < fx.token_count; ++i)
    {
        const struct token *token = &fx.tokens[i];

        if (token_is_punct(token, '{'))
            ++depth;
        else if (token_is_punct(token, '}') && depth)
            --depth;
        else if (token->type == T_ASM)
            fx_blank(&fx, i && token_is_punct(token - 1, '=') ? token[-1].start : token->start, token->end);
        else if (!depth && token_is(token, "technique"))
        {
            fx.position = i + 1;
            while (fx_peek(&fx)->type != T_EOF && !token_is_punct(fx_peek(&fx), '{')
                    && !token_is_punct(fx_peek(&fx), ';'))
                fx_next(&fx);
            if (token_is_punct(fx_peek(&fx), '{'))
                fx_skip_group(&fx, '{', '}');
            fx_blank(&fx, token->start, fx.tokens[fx.position - 1].end);
            i = fx.position - 1;
        }
    }

    fx_make_hlsl_source(&fx);
    free(fx.tokens);
    free(fx.blanks);
    return fx.hlsl_source;
}

static void blob_cleanup(struct blob *blob)
{
    free(blob->bytes);
    free(blob->profile);
    free(blob->entry);
}

HRESULT d3dx_port_compile_effect(const void *data, SIZE_T data_size, const char *filename,
        const D3D_SHADER_MACRO *macros, ID3DInclude *include, UINT flags,
        ID3DBlob **effect, ID3DBlob **messages)
{
    ID3DBlob *preprocessed = NULL, *preprocessor_messages = NULL;
    struct fx_compiler fx = {0};
    unsigned int i;
    HRESULT hr;

    if (effect)
        *effect = NULL;
    if (messages)
        *messages = NULL;

    fx.filename = filename;
    fx.flags = flags;

    hr = vkd3d_D3DPreprocess(data, data_size, filename, macros, include, &preprocessed, &preprocessor_messages);
    fx_append_messages(&fx, preprocessor_messages);
    if (FAILED(hr))
        goto done;

    fx.source = ID3D10Blob_GetBufferPointer(preprocessed);
    fx.source_size = ID3D10Blob_GetBufferSize(preprocessed);
    /* The preprocessor's output may or may not count a terminating zero. */
    while (fx.source_size && !fx.source[fx.source_size - 1])
        --fx.source_size;

    /* Offset 0 of the data area is the empty name, and object 0 is the loader's scratch object. */
    buffer_put_u32(&fx.data, 0);
    fx.object_count = 1;

    fx_tokenize(&fx);
    if (!fx_parse(&fx))
    {
        if (!fx.failed)
            fx_message(&fx, fx_peek(&fx), true, "syntax error");
        hr = E_FAIL;
        goto done;
    }

    if (effect)
        hr = fx_write(&fx, effect);
    if (SUCCEEDED(hr) && fx.failed)
        hr = E_FAIL;

done:
    if (fx.messages.size)
    {
        buffer_put(&fx.messages, "", 1);
        d3dx_port_blob_from_string((const char *)fx.messages.data, messages);
    }
    if (FAILED(hr) && effect && *effect)
    {
        ID3D10Blob_Release(*effect);
        *effect = NULL;
    }

    for (i = 0; i < fx.object_data_count; ++i)
        blob_cleanup(&fx.objects[i].blob);
    for (i = 0; i < fx.resource_count; ++i)
        blob_cleanup(&fx.resources[i].blob);
    for (i = 0; i < fx.parameter_count; ++i)
        free(fx.parameters[i].name);
    free(fx.objects);
    free(fx.resources);
    free(fx.parameters);
    free(fx.tokens);
    free(fx.blanks);
    free(fx.hlsl_source);
    free(fx.messages.data);
    free(fx.data.data);
    free(fx.parameter_records.data);
    free(fx.technique_records.data);
    if (preprocessed)
        ID3D10Blob_Release(preprocessed);
    return hr;
}
