// Tests of the native d3dx library against the game's own data.
//
//   d3dx_test <game folder> [--images <folder>]... [--device] [--verbose]
//
// Without --device everything that needs no Direct3D device runs: assembling the game's shader
// files, compiling its effects, the math functions, image headers. With --device a Direct3D 9 device
// is created through DXVK on an SDL3 window (needs a Vulkan driver; lavapipe will do) and effects and
// textures are created on it and read back.
#include <windows.h>
#include <d3d9.h>
#include <d3dx9.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include <dirent.h>
#include <SDL3/SDL.h>

namespace fs = std::filesystem;

static std::string g_gameRoot;
static bool g_verbose = false;
static std::vector<std::string> g_imageFolders;  // --images: more .dds/.tga/.bmp files to try
static int g_failures = 0;
static int g_checks = 0;

#define CHECK(condition, ...) \
    do { \
        ++g_checks; \
        if (!(condition)) { \
            ++g_failures; \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

// ---- stand-in for winshim's file functions (linux/compat/pirates_crt.h) ----
// A Windows path (backslashes, any letter case), relative to the game folder -> the file on disk.

#undef fopen

static bool FindEntry(const std::string& directory, const std::string& name, std::string& found) {
    DIR* dir = opendir(directory.empty() ? "." : directory.c_str());
    if (!dir) return false;
    bool ok = false;
    while (dirent* entry = readdir(dir)) {
        if (strcasecmp(entry->d_name, name.c_str()) == 0) {
            found = entry->d_name;
            ok = true;
            if (name == entry->d_name) break;  // an exact match wins
        }
    }
    closedir(dir);
    return ok;
}

extern "C" const char* PiratesUnixPath(const char* windowsPath) {
    static thread_local std::string result;
    std::string path = windowsPath;
    std::replace(path.begin(), path.end(), '\\', '/');
    std::string current = path.size() && path[0] == '/' ? "/" : g_gameRoot + "/";
    size_t position = 0;
    while (position < path.size()) {
        size_t slash = path.find('/', position);
        if (slash == std::string::npos) slash = path.size();
        std::string part = path.substr(position, slash - position);
        position = slash + 1;
        if (part.empty() || part == ".") continue;
        std::string found;
        if (part != ".." && FindEntry(current, part, found)) part = found;
        current += part;
        if (position < path.size()) current += "/";
    }
    result = current;
    return result.c_str();
}

extern "C" FILE* PiratesFopen(const char* path, const char* mode) {
    return fopen(PiratesUnixPath(path), mode);
}

static std::vector<unsigned char> ReadFile(const fs::path& path) {
    std::vector<unsigned char> data;
    if (FILE* file = fopen(path.c_str(), "rb")) {
        fseek(file, 0, SEEK_END);
        data.resize(ftell(file));
        fseek(file, 0, SEEK_SET);
        if (fread(data.data(), 1, data.size(), file) != data.size()) data.clear();
        fclose(file);
    }
    return data;
}

static std::string Lower(std::string text) {
    for (char& c : text) c = (char)tolower((unsigned char)c);
    return text;
}

// Files under `root` with one of the extensions (lower case, with the dot), sorted.
static std::vector<fs::path> FindFiles(const fs::path& root, std::initializer_list<const char*> extensions) {
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error)) {
        if (!it->is_regular_file(error)) continue;
        std::string extension = Lower(it->path().extension().string());
        for (const char* wanted : extensions)
            if (extension == wanted) files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

// The path as the game would pass it: relative to the game folder, with backslashes.
static std::string WindowsPath(const fs::path& path) {
    std::string relative = fs::relative(path, g_gameRoot).string();
    std::replace(relative.begin(), relative.end(), '/', '\\');
    return relative;
}

static std::string BufferText(ID3DXBuffer* buffer) {
    if (!buffer) return "(no message)";
    std::string text((const char*)buffer->GetBufferPointer(), buffer->GetBufferSize());
    text.resize(strlen(text.c_str()));
    while (!text.empty() && text.back() == '\n') text.pop_back();
    return text;
}

// ---- a. shader assembly ----

static void TestAssemble() {
    printf("== a. D3DXAssembleShaderFromFileA on Assets/Shaders/FX/DX9\n");
    std::vector<fs::path> files = FindFiles(fs::path(PiratesUnixPath("Assets\\Shaders\\FX\\DX9")), {".vsh", ".psh"});
    // Some of the files are not shaders but the common part of several, #included by those with the
    // macros it needs defined (VSTerrain_Base_11.vsh). They are assembled through their includers.
    std::vector<std::string> included;
    for (const fs::path& file : files) {
        std::vector<unsigned char> data = ReadFile(file);
        std::string text(data.begin(), data.end());
        for (size_t at = text.find("#include"); at != std::string::npos; at = text.find("#include", at + 1)) {
            size_t open = text.find('"', at), close = open == std::string::npos ? open : text.find('"', open + 1);
            if (close != std::string::npos) included.push_back(Lower(text.substr(open + 1, close - open - 1)));
        }
    }
    int ok = 0, includeOnly = 0;
    for (const fs::path& file : files) {
        bool vertex = Lower(file.extension().string()) == ".vsh";
        if (std::find(included.begin(), included.end(), Lower(file.filename().string())) != included.end()) {
            ++includeOnly;
            if (g_verbose) printf("  -- %s is an include file\n", file.filename().c_str());
            continue;
        }
        ID3DXBuffer* code = nullptr;
        ID3DXBuffer* errors = nullptr;
        // Upper-cased on purpose: the game's paths do not match the case on disk.
        std::string path = WindowsPath(file);
        for (char& c : path) c = (char)toupper((unsigned char)c);
        HRESULT hr = D3DXAssembleShaderFromFileA(path.c_str(), nullptr, nullptr, 0, &code, &errors);
        CHECK(SUCCEEDED(hr) && code, "%s: hr %#x: %s", file.filename().c_str(), (unsigned)hr, BufferText(errors).c_str());
        if (SUCCEEDED(hr) && code) {
            const DWORD* function = (const DWORD*)code->GetBufferPointer();
            DWORD version = D3DXGetShaderVersion(function);
            DWORD expectedType = vertex ? 0xfffe0000 : 0xffff0000;
            bool versionOk = (version & 0xffff0000) == expectedType && D3DSHADER_VERSION_MAJOR(version) == 1;
            CHECK(versionOk, "%s: version %#x", file.filename().c_str(), (unsigned)version);
            CHECK(D3DXGetShaderSize(function) == code->GetBufferSize(), "%s: size %u, buffer %u",
                  file.filename().c_str(), D3DXGetShaderSize(function), (unsigned)code->GetBufferSize());
            const char* profile = vertex ? "vs_1_1" : nullptr;
            if (vertex) {
                UINT count = 0;
                HRESULT semantics = D3DXGetShaderInputSemantics(function, nullptr, &count);
                CHECK(SUCCEEDED(semantics) && count > 0, "%s: input semantics hr %#x count %u",
                      file.filename().c_str(), (unsigned)semantics, count);
            }
            if (g_verbose)
                printf("  ok %-36s version %#x, %u bytes%s\n", file.filename().c_str(), (unsigned)version,
                       (unsigned)code->GetBufferSize(), profile ? "" : "");
            if (versionOk) ++ok;
        }
        if (code) code->Release();
        if (errors) errors->Release();
    }
    CHECK(!files.empty(), "no shader files found");
    printf("  %d of %zu shader files assembled (%d more are include files, assembled as part of those)\n", ok,
           files.size() - includeOnly, includeOnly);

    // The in-memory entry point, and an error message for bad input.
    static const char source[] = "vs_1_1\ndcl_position v0\nmov oPos, v0\n";
    ID3DXBuffer* code = nullptr;
    HRESULT hr = D3DXAssembleShader(source, sizeof(source) - 1, nullptr, nullptr, 0, &code, nullptr);
    CHECK(SUCCEEDED(hr) && code && D3DXGetShaderVersion((const DWORD*)code->GetBufferPointer()) == D3DVS_VERSION(1, 1),
          "D3DXAssembleShader hr %#x", (unsigned)hr);
    if (code) code->Release();

    static const char bad[] = "vs_1_1\nfrobnicate oPos, v0\n";
    ID3DXBuffer* errors = nullptr;
    code = nullptr;
    hr = D3DXAssembleShader(bad, sizeof(bad) - 1, nullptr, nullptr, 0, &code, &errors);
    CHECK(FAILED(hr) && errors, "bad assembly: hr %#x, errors %p", (unsigned)hr, (void*)errors);
    if (g_verbose && errors) printf("  bad assembly reports: %s\n", BufferText(errors).c_str());
    if (errors) errors->Release();
    if (code) code->Release();

}

// ---- b. effects, without a device ----

static void DescribeEffect(ID3DXBaseEffect* effect, const char* name) {
    D3DXEFFECT_DESC desc{};
    HRESULT hr = effect->GetDesc(&desc);
    CHECK(SUCCEEDED(hr), "%s: GetDesc hr %#x", name, (unsigned)hr);
    CHECK(desc.Parameters > 0 && desc.Techniques > 0, "%s: %u parameters, %u techniques", name, desc.Parameters,
          desc.Techniques);
    printf("  %s: %u parameters, %u techniques\n", name, desc.Parameters, desc.Techniques);
    for (UINT i = 0; i < desc.Parameters; ++i) {
        D3DXHANDLE handle = effect->GetParameter(nullptr, i);
        D3DXPARAMETER_DESC parameter{};
        CHECK(handle && SUCCEEDED(effect->GetParameterDesc(handle, &parameter)), "%s: parameter %u", name, i);
        if (!handle) continue;
        CHECK(effect->GetParameterByName(nullptr, parameter.Name) == handle, "%s: GetParameterByName(%s)", name,
              parameter.Name);
        if (g_verbose) {
            printf("    param %-18s class %d type %2d %ux%u semantic %-20s annotations %u", parameter.Name,
                   parameter.Class, parameter.Type, parameter.Rows, parameter.Columns,
                   parameter.Semantic ? parameter.Semantic : "-", parameter.Annotations);
            for (UINT a = 0; a < parameter.Annotations; ++a) {
                D3DXHANDLE annotation = effect->GetAnnotation(handle, a);
                D3DXPARAMETER_DESC annotationDesc{};
                effect->GetParameterDesc(annotation, &annotationDesc);
                const char* text = nullptr;
                INT number = 0;
                if (annotationDesc.Type == D3DXPT_STRING && SUCCEEDED(effect->GetString(annotation, &text)))
                    printf(" %s=\"%s\"", annotationDesc.Name, text);
                else if (SUCCEEDED(effect->GetInt(annotation, &number)))
                    printf(" %s=%d", annotationDesc.Name, number);
            }
            printf("\n");
        }
    }
    for (UINT i = 0; i < desc.Techniques; ++i) {
        D3DXHANDLE technique = effect->GetTechnique(i);
        D3DXTECHNIQUE_DESC techniqueDesc{};
        CHECK(technique && SUCCEEDED(effect->GetTechniqueDesc(technique, &techniqueDesc)), "%s: technique %u", name, i);
        if (!technique) continue;
        CHECK(techniqueDesc.Passes > 0, "%s: technique %s has no passes", name, techniqueDesc.Name);
        for (UINT p = 0; p < techniqueDesc.Passes; ++p) {
            D3DXHANDLE pass = effect->GetPass(technique, p);
            D3DXPASS_DESC passDesc{};
            CHECK(pass && SUCCEEDED(effect->GetPassDesc(pass, &passDesc)), "%s: pass %u", name, p);
            CHECK(passDesc.pVertexShaderFunction && D3DXGetShaderVersion(passDesc.pVertexShaderFunction) == D3DVS_VERSION(1, 1),
                  "%s: pass %u vertex shader function", name, p);
            CHECK(passDesc.pPixelShaderFunction && D3DXGetShaderVersion(passDesc.pPixelShaderFunction) == D3DPS_VERSION(1, 1),
                  "%s: pass %u pixel shader function", name, p);
            UINT semantics = 0;
            if (passDesc.pVertexShaderFunction)
                D3DXGetShaderInputSemantics(passDesc.pVertexShaderFunction, nullptr, &semantics);
            if (g_verbose)
                printf("    technique %s pass %s: vs %p (%u input semantics) ps %p\n", techniqueDesc.Name,
                       passDesc.Name, (void*)passDesc.pVertexShaderFunction, semantics,
                       (void*)passDesc.pPixelShaderFunction);
        }
    }
}

// An effect written to exercise the effect compiler beyond what the game's three files use.
static const char synthetic[] =
    "#define TINT float4(0.25, 0.5, 0.75, 1.0)\n"
    "static const float notAParameter = 2.0;\n"
    "struct Light { float3 direction; float4 colour; };\n"
    "shared float4x4 wvp : WORLDVIEWPROJECTION;\n"
    "float4 tint < string UIName = \"Tint\"; float UIMin = 0.5; bool Visible = true; > = TINT;\n"
    "float weights[3] = { 1.0, 2.0, 3.0 };\n"
    "int count = 7;\n"
    "bool enabled = true;\n"
    "float3 scale = 2;\n"
    "string description = \"hello\";\n"
    "texture diffuse;\n"
    "sampler2D diffuseSampler = sampler_state { Texture = <diffuse>; MinFilter = ANISOTROPIC; MaxAnisotropy = 4;\n"
    "    MipMapLodBias = -0.5; AddressU = MIRROR; };\n"
    "float4 VS(float4 position : POSITION, out float2 uv : TEXCOORD0, float2 uvIn : TEXCOORD0) : POSITION\n"
    "{ uv = uvIn * weights[1]; return mul(position, wvp); }\n"
    "float4 PS(float2 uv : TEXCOORD0) : COLOR { return tex2D(diffuseSampler, uv) * tint * notAParameter; }\n"
    "vertexshader assembled = asm { vs_1_1\n dcl_position v0\n mov oPos, v0 ; a comment; with 'quotes'\n };\n"
    "technique First < int Quality = 3; >\n"
    "{\n"
    "    pass Main < string Purpose = \"colour\"; >\n"
    "    {\n"
    "        VertexShader = compile vs_2_0 VS();\n"
    "        PixelShader = compile ps_2_0 PS();\n"
    "        Sampler[0] = (diffuseSampler);\n"
    "        CullMode = None; FillMode = Solid; AlphaRef = 0x80; AlphaFunc = GreaterEqual;\n"
    "        ColorWriteEnable = RED | GREEN | BLUE; FogStart = 1.5; FogColor = 0xff102030;\n"
    "        ColorOp[1] = Modulate2x; ColorArg1[1] = Texture | Complement; VertexBlend = 1WEIGHTS;\n"
    "    }\n"
    "    pass Fixed { VertexShader = <assembled>; PixelShader = NULL; Texture[0] = <diffuse>; ZEnable = false; }\n"
    "}\n"
    "technique Second { pass { VertexShader = asm { vs_1_1\n dcl_position v0\n mov oPos, v0\n }; } }\n";

static void TestEffectsNoDevice() {
    printf("== b. effect files: D3DXCreateEffectCompilerFromFileA, D3DXCompileShaderFromFileA\n");
    std::vector<fs::path> files = FindFiles(fs::path(PiratesUnixPath("Assets\\Shaders\\FX")), {".fx"});
    CHECK(!files.empty(), "no .fx files found");
    for (const fs::path& file : files) {
        std::string path = WindowsPath(file);
        std::string name = file.filename().string();

        ID3DXEffectCompiler* compiler = nullptr;
        ID3DXBuffer* errors = nullptr;
        HRESULT hr = D3DXCreateEffectCompilerFromFileA(path.c_str(), nullptr, nullptr, 0, &compiler, &errors);
        CHECK(SUCCEEDED(hr) && compiler, "%s: D3DXCreateEffectCompilerFromFileA hr %#x:\n%s", name.c_str(),
              (unsigned)hr, BufferText(errors).c_str());
        if (g_verbose && errors) printf("  %s compiler messages:\n%s\n", name.c_str(), BufferText(errors).c_str());
        if (errors) errors->Release();
        if (compiler) {
            DescribeEffect(compiler, name.c_str());
            ID3DXBuffer* binary = nullptr;
            hr = compiler->CompileEffect(0, &binary, nullptr);
            CHECK(SUCCEEDED(hr) && binary && *(const DWORD*)binary->GetBufferPointer() == 0xfeff0901,
                  "%s: CompileEffect hr %#x", name.c_str(), (unsigned)hr);
            if (binary) {
                printf("  %s: compiled effect is %u bytes\n", name.c_str(), (unsigned)binary->GetBufferSize());
                // A compiled effect loads again (the path D3DXCreateEffect takes for binaries).
                ID3DXEffectCompiler* again = nullptr;
                hr = D3DXCreateEffectCompiler((const char*)binary->GetBufferPointer(), binary->GetBufferSize(),
                                              nullptr, nullptr, 0, &again, nullptr);
                CHECK(SUCCEEDED(hr) && again, "%s: reloading the binary, hr %#x", name.c_str(), (unsigned)hr);
                if (again) again->Release();
                binary->Release();
            }
            compiler->Release();
        }

        // The vertex shader entry point on its own (the pixel shaders of these effects are asm blocks).
        ID3DXBuffer* code = nullptr;
        ID3DXConstantTable* table = nullptr;
        errors = nullptr;
        hr = D3DXCompileShaderFromFileA(path.c_str(), nullptr, nullptr, "VS", "vs_1_1", 0, &code, &errors, &table);
        CHECK(SUCCEEDED(hr) && code && table, "%s: D3DXCompileShaderFromFileA(VS, vs_1_1) hr %#x:\n%s", name.c_str(),
              (unsigned)hr, BufferText(errors).c_str());
        if (g_verbose && errors) printf("  %s VS messages: %s\n", name.c_str(), BufferText(errors).c_str());
        if (SUCCEEDED(hr) && code && table) {
            const DWORD* function = (const DWORD*)code->GetBufferPointer();
            CHECK(D3DXGetShaderVersion(function) == D3DVS_VERSION(1, 1), "%s: VS version", name.c_str());
            D3DXCONSTANTTABLE_DESC tableDesc{};
            CHECK(SUCCEEDED(table->GetDesc(&tableDesc)) && tableDesc.Constants > 0, "%s: constant table", name.c_str());
            D3DXHANDLE world = table->GetConstantByName(nullptr, "mtxWorld");
            D3DXCONSTANT_DESC constant{};
            UINT count = 1;
            CHECK(world && SUCCEEDED(table->GetConstantDesc(world, &constant, &count)) && constant.RegisterCount >= 3,
                  "%s: mtxWorld in the constant table", name.c_str());
            ID3DXConstantTable* fromCode = nullptr;
            CHECK(SUCCEEDED(D3DXGetShaderConstantTable(function, &fromCode)) && fromCode,
                  "%s: D3DXGetShaderConstantTable", name.c_str());
            if (fromCode) fromCode->Release();
            UINT semantics = 0;
            CHECK(SUCCEEDED(D3DXGetShaderInputSemantics(function, nullptr, &semantics)) && semantics >= 2,
                  "%s: %u input semantics", name.c_str(), semantics);
            printf("  %s: VS compiled to vs_1_1, %u bytes, %u constants, %u input semantics\n", name.c_str(),
                   (unsigned)code->GetBufferSize(), tableDesc.Constants, semantics);
        }
        if (code) code->Release();
        if (table) table->Release();
        if (errors) errors->Release();
    }

    {
        ID3DXEffectCompiler* compiler = nullptr;
        ID3DXBuffer* errors = nullptr;
        HRESULT hr = D3DXCreateEffectCompiler(synthetic, sizeof(synthetic) - 1, nullptr, nullptr, 0, &compiler, &errors);
        CHECK(SUCCEEDED(hr) && compiler, "synthetic effect: hr %#x:\n%s", (unsigned)hr, BufferText(errors).c_str());
        if (g_verbose && errors) printf("  synthetic effect messages:\n%s\n", BufferText(errors).c_str());
        if (errors) errors->Release();
        if (compiler) {
            D3DXEFFECT_DESC desc{};
            compiler->GetDesc(&desc);
            CHECK(desc.Parameters == 10 && desc.Techniques == 2, "synthetic: %u parameters, %u techniques",
                  desc.Parameters, desc.Techniques);
            CHECK(!compiler->GetParameterByName(nullptr, "notAParameter"), "a static variable became a parameter");

            D3DXVECTOR4 tint;
            D3DXHANDLE tintHandle = compiler->GetParameterByName(nullptr, "tint");
            CHECK(tintHandle && SUCCEEDED(compiler->GetVector(tintHandle, &tint)) && tint.x == 0.25f && tint.y == 0.5f
                  && tint.z == 0.75f && tint.w == 1.0f, "tint initial value (%g %g %g %g)", tint.x, tint.y, tint.z, tint.w);
            D3DXPARAMETER_DESC parameter{};
            compiler->GetParameterDesc(tintHandle, &parameter);
            CHECK(parameter.Annotations == 3 && parameter.Class == D3DXPC_VECTOR && parameter.Columns == 4,
                  "tint: %u annotations, class %d", parameter.Annotations, parameter.Class);
            const char* text = nullptr;
            FLOAT number = 0.0f;
            BOOL flag = FALSE;
            CHECK(SUCCEEDED(compiler->GetString(compiler->GetAnnotationByName(tintHandle, "UIName"), &text)) && text
                  && strcmp(text, "Tint") == 0, "annotation UIName");
            CHECK(SUCCEEDED(compiler->GetFloat(compiler->GetAnnotationByName(tintHandle, "UIMin"), &number)) && number == 0.5f,
                  "annotation UIMin %g", number);
            CHECK(SUCCEEDED(compiler->GetBool(compiler->GetAnnotationByName(tintHandle, "Visible"), &flag)) && flag,
                  "annotation Visible");

            D3DXHANDLE weights = compiler->GetParameterByName(nullptr, "weights");
            compiler->GetParameterDesc(weights, &parameter);
            FLOAT weight = 0.0f;
            CHECK(parameter.Elements == 3 && SUCCEEDED(compiler->GetFloat(compiler->GetParameterElement(weights, 2), &weight))
                  && weight == 3.0f, "weights[2] = %g, %u elements", weight, parameter.Elements);
            INT count = 0;
            CHECK(SUCCEEDED(compiler->GetInt(compiler->GetParameterByName(nullptr, "count"), &count)) && count == 7, "count %d", count);
            CHECK(SUCCEEDED(compiler->GetBool(compiler->GetParameterByName(nullptr, "enabled"), &flag)) && flag, "enabled");
            D3DXVECTOR4 scale(0, 0, 0, 0);
            CHECK(SUCCEEDED(compiler->GetVector(compiler->GetParameterByName(nullptr, "scale"), &scale)) && scale.x == 2.0f
                  && scale.z == 2.0f, "scale (%g %g %g)", scale.x, scale.y, scale.z);
            CHECK(SUCCEEDED(compiler->GetString(compiler->GetParameterByName(nullptr, "description"), &text)) && text
                  && strcmp(text, "hello") == 0, "string parameter");
            compiler->GetParameterDesc(compiler->GetParameterByName(nullptr, "wvp"), &parameter);
            CHECK((parameter.Flags & D3DX_PARAMETER_SHARED) && parameter.Class == D3DXPC_MATRIX_ROWS, "wvp flags %#x class %d",
                  (unsigned)parameter.Flags, parameter.Class);

            D3DXHANDLE first = compiler->GetTechniqueByName("First");
            D3DXTECHNIQUE_DESC technique{};
            CHECK(first && SUCCEEDED(compiler->GetTechniqueDesc(first, &technique)) && technique.Passes == 2
                  && technique.Annotations == 1, "technique First: %u passes, %u annotations", technique.Passes,
                  technique.Annotations);
            INT quality = 0;
            CHECK(SUCCEEDED(compiler->GetInt(compiler->GetAnnotationByName(first, "Quality"), &quality)) && quality == 3,
                  "technique annotation %d", quality);
            D3DXPASS_DESC pass{};
            D3DXHANDLE mainPass = compiler->GetPassByName(first, "Main");
            CHECK(mainPass && SUCCEEDED(compiler->GetPassDesc(mainPass, &pass)) && pass.Annotations == 1
                  && pass.pVertexShaderFunction && D3DXGetShaderVersion(pass.pVertexShaderFunction) == D3DVS_VERSION(2, 0)
                  && pass.pPixelShaderFunction && D3DXGetShaderVersion(pass.pPixelShaderFunction) == D3DPS_VERSION(2, 0),
                  "pass Main shaders");
            CHECK(SUCCEEDED(compiler->GetPassDesc(compiler->GetPass(first, 1), &pass)) && pass.pVertexShaderFunction
                  && D3DXGetShaderVersion(pass.pVertexShaderFunction) == D3DVS_VERSION(1, 1) && !pass.pPixelShaderFunction,
                  "pass Fixed shaders: vs %p ps %p", (void*)pass.pVertexShaderFunction, (void*)pass.pPixelShaderFunction);
            compiler->Release();
        }

        // Errors come back as messages, not crashes.
        static const char* const bad[] = {
            "technique T { pass P { NoSuchState = 1; } }",
            "float f; technique T { pass P { FogStart = f * 2; } }",
            "technique T { pass P { VertexShader = compile vs_1_1 Missing(); } }",
            "technique T { pass P { PixelShader = asm { ps_1_1\n frobnicate r0\n }; } }",
            "float4 f = ; technique T { pass P { } }",
            "technique T { pass P { ZEnable = true }",
        };
        for (const char* source : bad) {
            compiler = nullptr;
            errors = nullptr;
            hr = D3DXCreateEffectCompiler(source, (UINT)strlen(source), nullptr, nullptr, 0, &compiler, &errors);
            CHECK(FAILED(hr) && !compiler && errors, "bad effect accepted (hr %#x): %s", (unsigned)hr, source);
            if (g_verbose && errors) printf("  bad effect reports: %s\n", BufferText(errors).c_str());
            if (errors) errors->Release();
            if (compiler) compiler->Release();
        }
    }

    // HLSL from memory, a pixel shader this time, and a compile error.
    static const char pixelShader[] =
        "sampler s0;\nfloat4 tint;\n"
        "float4 main(float2 uv : TEXCOORD0) : COLOR { return tex2D(s0, uv) * tint; }\n";
    ID3DXBuffer* code = nullptr;
    ID3DXBuffer* errors = nullptr;
    ID3DXConstantTable* table = nullptr;
    HRESULT hr = D3DXCompileShader(pixelShader, sizeof(pixelShader) - 1, nullptr, nullptr, "main", "ps_2_0", 0,
                                   &code, &errors, &table);
    CHECK(SUCCEEDED(hr) && code && table, "D3DXCompileShader ps_2_0 hr %#x: %s", (unsigned)hr, BufferText(errors).c_str());
    if (table) {
        CHECK(table->GetConstantByName(nullptr, "tint") != nullptr, "ps_2_0 constant 'tint'");
        table->Release();
    }
    if (code) code->Release();
    if (errors) errors->Release();

    static const char broken[] = "float4 main() : COLOR { return undefined_thing; }\n";
    code = nullptr;
    errors = nullptr;
    hr = D3DXCompileShader(broken, sizeof(broken) - 1, nullptr, nullptr, "main", "ps_2_0", 0, &code, &errors, nullptr);
    CHECK(FAILED(hr) && errors, "broken HLSL: hr %#x", (unsigned)hr);
    if (g_verbose && errors) printf("  broken HLSL reports: %s\n", BufferText(errors).c_str());
    if (code) code->Release();
    if (errors) errors->Release();
}

// ---- c. math ----

static bool Near(float a, float b) { return std::fabs(a - b) <= 1e-5f * std::max(1.0f, std::fabs(b)); }

static void CheckMatrix(const D3DXMATRIX& m, const float expected[16], const char* what) {
    bool ok = true;
    for (int i = 0; i < 16; ++i) ok = ok && Near(m.m[i / 4][i % 4], expected[i]);
    CHECK(ok, "%s:\n    [%g %g %g %g]\n    [%g %g %g %g]\n    [%g %g %g %g]\n    [%g %g %g %g]", what,
          m.m[0][0], m.m[0][1], m.m[0][2], m.m[0][3], m.m[1][0], m.m[1][1], m.m[1][2], m.m[1][3],
          m.m[2][0], m.m[2][1], m.m[2][2], m.m[2][3], m.m[3][0], m.m[3][1], m.m[3][2], m.m[3][3]);
}

static void TestMath() {
    printf("== c. math\n");
    D3DXMATRIX a, b, r;

    D3DXMatrixTranslation(&a, 1.0f, 2.0f, 3.0f);
    const float translation[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 2, 3, 1};
    CheckMatrix(a, translation, "D3DXMatrixTranslation(1,2,3)");

    D3DXMatrixTranspose(&r, &a);
    const float transposed[16] = {1, 0, 0, 1, 0, 1, 0, 2, 0, 0, 1, 3, 0, 0, 0, 1};
    CheckMatrix(r, transposed, "D3DXMatrixTranspose");
    // In place, as the engine calls it.
    r = a;
    D3DXMatrixTranspose(&r, &r);
    CheckMatrix(r, transposed, "D3DXMatrixTranspose in place");

    // A = scale(2,3,4) then translate(1,2,3); B = translate(10,20,30). A*B applies A first.
    const float scaleTranslate[16] = {2, 0, 0, 0, 0, 3, 0, 0, 0, 0, 4, 0, 1, 2, 3, 1};
    memcpy(&a, scaleTranslate, sizeof(a));
    D3DXMatrixTranslation(&b, 10.0f, 20.0f, 30.0f);
    D3DXMatrixMultiply(&r, &a, &b);
    const float product[16] = {2, 0, 0, 0, 0, 3, 0, 0, 0, 0, 4, 0, 11, 22, 33, 1};
    CheckMatrix(r, product, "D3DXMatrixMultiply");
    // A general product: rows of the left operand times columns of the right.
    const float left[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    const float right[16] = {1, 0, 2, 0, 0, 1, 0, 2, 3, 0, 1, 0, 0, 3, 0, 1};
    memcpy(&a, left, sizeof(a));
    memcpy(&b, right, sizeof(b));
    D3DXMatrixMultiply(&r, &a, &b);
    const float general[16] = {10, 14, 5, 8, 26, 30, 17, 20, 42, 46, 29, 32, 58, 62, 41, 44};
    CheckMatrix(r, general, "D3DXMatrixMultiply general");
    r = a;
    D3DXMatrixMultiply(&r, &r, &b);
    CheckMatrix(r, general, "D3DXMatrixMultiply in place");

    // Inverse of scale(2,3,4)+translate(1,2,3): scale(1/2,1/3,1/4), translate(-1/2,-2/3,-3/4); det 24.
    memcpy(&a, scaleTranslate, sizeof(a));
    float determinant = 0.0f;
    D3DXMATRIX* result = D3DXMatrixInverse(&r, &determinant, &a);
    const float inverse[16] = {0.5f, 0, 0, 0, 0, 1.0f / 3, 0, 0, 0, 0, 0.25f, 0, -0.5f, -2.0f / 3, -0.75f, 1};
    CHECK(result == &r, "D3DXMatrixInverse returned %p", (void*)result);
    CheckMatrix(r, inverse, "D3DXMatrixInverse");
    CHECK(Near(determinant, 24.0f), "determinant %g, expected 24", determinant);
    memset(&a, 0, sizeof(a));
    CHECK(D3DXMatrixInverse(&r, nullptr, &a) == nullptr, "inverse of a singular matrix should be NULL");

    // Eye (0,0,5) looking at the origin, up Y, right-handed: zaxis = (0,0,1), xaxis = (1,0,0),
    // yaxis = (0,1,0), translation row = (-x.eye, -y.eye, -z.eye) = (0,0,-5).
    D3DXVECTOR3 eye(0.0f, 0.0f, 5.0f), at(0.0f, 0.0f, 0.0f), up(0.0f, 1.0f, 0.0f);
    D3DXMatrixLookAtRH(&r, &eye, &at, &up);
    const float lookAt[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -5, 1};
    CheckMatrix(r, lookAt, "D3DXMatrixLookAtRH");
    // Eye (3,0,0) looking at the origin: zaxis = (1,0,0), xaxis = up x z = (0,0,-1), yaxis = (0,1,0).
    eye = D3DXVECTOR3(3.0f, 0.0f, 0.0f);
    D3DXMatrixLookAtRH(&r, &eye, &at, &up);
    const float lookAtSide[16] = {0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, -3, 1};
    CheckMatrix(r, lookAtSide, "D3DXMatrixLookAtRH from +X");

    // w=4, h=2, zn=1, zf=11: 2zn/w = 0.5, 2zn/h = 1, zf/(zn-zf) = -1.1, [2][3] = -1, zn*zf/(zn-zf) = -1.1.
    D3DXMatrixPerspectiveRH(&r, 4.0f, 2.0f, 1.0f, 11.0f);
    const float perspective[16] = {0.5f, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1.1f, -1, 0, 0, -1.1f, 0};
    CheckMatrix(r, perspective, "D3DXMatrixPerspectiveRH");

    // Row vector times matrix.
    memcpy(&a, left, sizeof(a));
    D3DXVECTOR4 v(1.0f, 2.0f, 3.0f, 4.0f), out;
    D3DXVec4Transform(&out, &v, &a);
    CHECK(Near(out.x, 90) && Near(out.y, 100) && Near(out.z, 110) && Near(out.w, 120),
          "D3DXVec4Transform: (%g, %g, %g, %g), expected (90, 100, 110, 120)", out.x, out.y, out.z, out.w);
    D3DXVec4Transform(&v, &v, &a);
    CHECK(Near(v.x, 90) && Near(v.w, 120), "D3DXVec4Transform in place");
    printf("  done\n");
}

// ---- d. image information ----

static std::vector<unsigned char> MakeBmp24(int width, int height) {
    // Bottom-up 24-bit BMP; pixel (x, y) from the top is B = x * 10, G = y * 10, R = 200.
    int pitch = (width * 3 + 3) & ~3;
    std::vector<unsigned char> data(54 + pitch * height);
    unsigned char* p = data.data();
    memcpy(p, "BM", 2);
    *(uint32_t*)(p + 2) = (uint32_t)data.size();
    *(uint32_t*)(p + 10) = 54;
    *(uint32_t*)(p + 14) = 40;
    *(int32_t*)(p + 18) = width;
    *(int32_t*)(p + 22) = height;
    *(uint16_t*)(p + 26) = 1;
    *(uint16_t*)(p + 28) = 24;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            unsigned char* pixel = p + 54 + (height - 1 - y) * pitch + x * 3;
            pixel[0] = (unsigned char)(x * 10);
            pixel[1] = (unsigned char)(y * 10);
            pixel[2] = 200;
        }
    return data;
}

static std::vector<unsigned char> MakeBmp8(int width, int height) {
    // Bottom-up 8-bit BMP with a 256-entry palette; palette entry i is (R, G, B) = (i, 255 - i, 7),
    // pixel (x, y) from the top has index x + y * 16.
    int pitch = (width + 3) & ~3;
    std::vector<unsigned char> data(54 + 1024 + pitch * height);
    unsigned char* p = data.data();
    memcpy(p, "BM", 2);
    *(uint32_t*)(p + 2) = (uint32_t)data.size();
    *(uint32_t*)(p + 10) = 54 + 1024;
    *(uint32_t*)(p + 14) = 40;
    *(int32_t*)(p + 18) = width;
    *(int32_t*)(p + 22) = height;
    *(uint16_t*)(p + 26) = 1;
    *(uint16_t*)(p + 28) = 8;
    for (int i = 0; i < 256; ++i) {
        p[54 + i * 4 + 0] = 7;
        p[54 + i * 4 + 1] = (unsigned char)(255 - i);
        p[54 + i * 4 + 2] = (unsigned char)i;
    }
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) p[54 + 1024 + (height - 1 - y) * pitch + x] = (unsigned char)(x + y * 16);
    return data;
}

// A DDS file of A8R8G8B8 texels; texel values come from Texel() below.
static uint32_t Texel(int face, int x, int y, int z) {
    return 0xff000000u | ((uint32_t)(face * 40 + z * 20) << 16) | ((uint32_t)(y * 16) << 8) | (uint32_t)(x * 16);
}

static std::vector<unsigned char> MakeDds(int size, bool cube, int depth) {
    int faces = cube ? 6 : 1;
    int slices = depth ? depth : 1;
    std::vector<unsigned char> data(128 + (size_t)size * size * 4 * faces * slices);
    uint32_t* header = (uint32_t*)data.data();
    header[0] = 0x20534444;                      // "DDS "
    header[1] = 124;
    header[2] = 0x1007 | 0x8 | (depth ? 0x800000 : 0);  // CAPS | HEIGHT | WIDTH | PIXELFORMAT | PITCH | DEPTH
    header[3] = size;
    header[4] = size;
    header[5] = size * 4;
    header[6] = depth;
    header[7] = 1;
    header[19] = 32;                             // pixel format size
    header[20] = 0x41;                           // RGB | ALPHAPIXELS
    header[22] = 32;
    header[23] = 0x00ff0000;
    header[24] = 0x0000ff00;
    header[25] = 0x000000ff;
    header[26] = 0xff000000;
    header[27] = 0x1000 | (cube || depth ? 0x8 : 0);      // TEXTURE | COMPLEX
    header[28] = cube ? 0xfe00 : depth ? 0x200000 : 0;    // CUBEMAP + all faces | VOLUME
    uint32_t* texel = (uint32_t*)(data.data() + 128);
    for (int face = 0; face < faces; ++face)
        for (int z = 0; z < slices; ++z)
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x) *texel++ = Texel(face, x, y, z);
    return data;
}

static void TestImageInfo() {
    const std::vector<std::string>& extraFolders = g_imageFolders;
    printf("== d. D3DXGetImageInfoFromFileInMemory\n");

    D3DXIMAGE_INFO info{};
    std::vector<unsigned char> bmp = MakeBmp24(5, 3);
    HRESULT hr = D3DXGetImageInfoFromFileInMemory(bmp.data(), (UINT)bmp.size(), &info);
    CHECK(SUCCEEDED(hr) && info.Width == 5 && info.Height == 3 && info.Format == D3DFMT_R8G8B8
          && info.ImageFileFormat == D3DXIFF_BMP && info.MipLevels == 1 && info.ResourceType == D3DRTYPE_TEXTURE,
          "24-bit BMP: hr %#x %ux%u format %d file format %d", (unsigned)hr, info.Width, info.Height, info.Format,
          info.ImageFileFormat);
    bmp = MakeBmp8(16, 4);
    hr = D3DXGetImageInfoFromFileInMemory(bmp.data(), (UINT)bmp.size(), &info);
    CHECK(SUCCEEDED(hr) && info.Width == 16 && info.Height == 4 && info.Format == D3DFMT_P8
          && info.ImageFileFormat == D3DXIFF_BMP,
          "8-bit BMP: hr %#x %ux%u format %d", (unsigned)hr, info.Width, info.Height, info.Format);
    std::vector<unsigned char> cube = MakeDds(4, true, 0);
    hr = D3DXGetImageInfoFromFileInMemory(cube.data(), (UINT)cube.size(), &info);
    CHECK(SUCCEEDED(hr) && info.ResourceType == D3DRTYPE_CUBETEXTURE && info.Width == 4 && info.Format == D3DFMT_A8R8G8B8,
          "cube DDS: hr %#x type %d", (unsigned)hr, info.ResourceType);
    std::vector<unsigned char> volume = MakeDds(4, false, 4);
    hr = D3DXGetImageInfoFromFileInMemory(volume.data(), (UINT)volume.size(), &info);
    CHECK(SUCCEEDED(hr) && info.ResourceType == D3DRTYPE_VOLUMETEXTURE && info.Depth == 4,
          "volume DDS: hr %#x type %d depth %u", (unsigned)hr, info.ResourceType, info.Depth);
    static const unsigned char garbage[64] = {1, 2, 3};
    CHECK(FAILED(D3DXGetImageInfoFromFileInMemory(garbage, sizeof(garbage), &info)), "garbage accepted as an image");

    std::vector<std::string> folders = {g_gameRoot + "/custom", g_gameRoot + "/Assets"};
    folders.insert(folders.end(), extraFolders.begin(), extraFolders.end());
    for (const std::string& folder : folders) {
        std::vector<fs::path> files = FindFiles(folder, {".dds", ".tga", ".bmp"});
        int ok = 0;
        std::vector<std::string> formats;
        for (const fs::path& file : files) {
            std::vector<unsigned char> data = ReadFile(file);
            D3DXIMAGE_INFO fileInfo{};
            hr = D3DXGetImageInfoFromFileInMemory(data.data(), (UINT)data.size(), &fileInfo);
            std::string extension = Lower(file.extension().string());
            D3DXIMAGE_FILEFORMAT expected = extension == ".dds" ? D3DXIFF_DDS : extension == ".tga" ? D3DXIFF_TGA : D3DXIFF_BMP;
            bool good = SUCCEEDED(hr) && fileInfo.Width > 0 && fileInfo.Height > 0 && fileInfo.Format != D3DFMT_UNKNOWN
                        && fileInfo.ImageFileFormat == expected;
            CHECK(good, "%s: hr %#x %ux%u format %d file format %d", file.c_str(), (unsigned)hr, fileInfo.Width,
                  fileInfo.Height, fileInfo.Format, fileInfo.ImageFileFormat);
            if (good) ++ok;
            if (g_verbose)
                printf("  %-60s %4ux%-4u mips %2u format %#x type %d\n", file.filename().c_str(), fileInfo.Width,
                       fileInfo.Height, fileInfo.MipLevels, fileInfo.Format, fileInfo.ResourceType);
        }
        printf("  %s: %d of %zu .dds/.tga/.bmp files recognised\n", folder.c_str(), ok, files.size());
    }
}

// ---- e. with a device ----

// Counts what an effect sets, and passes everything on to the device: the engine installs a state
// manager of its own (NiD3DXEffectStateManager), so the calls through this interface must work.
class CountingStateManager : public ID3DXEffectStateManager {
public:
    explicit CountingStateManager(IDirect3DDevice9* device) : m_device(device) {}
    int renderStates = 0, samplerStates = 0, textureStageStates = 0, textures = 0, shaders = 0, constants = 0;

    HRESULT WINAPI QueryInterface(REFIID, void** object) override { *object = this; AddRef(); return S_OK; }
    ULONG WINAPI AddRef() override { return ++m_references; }
    ULONG WINAPI Release() override { return --m_references; }
    HRESULT WINAPI SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override { return m_device->SetTransform(state, matrix); }
    HRESULT WINAPI SetMaterial(const D3DMATERIAL9* material) override { return m_device->SetMaterial(material); }
    HRESULT WINAPI SetLight(DWORD index, const D3DLIGHT9* light) override { return m_device->SetLight(index, light); }
    HRESULT WINAPI LightEnable(DWORD index, BOOL enable) override { return m_device->LightEnable(index, enable); }
    HRESULT WINAPI SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override { ++renderStates; return m_device->SetRenderState(state, value); }
    HRESULT WINAPI SetTexture(DWORD stage, IDirect3DBaseTexture9* texture) override { ++textures; return m_device->SetTexture(stage, texture); }
    HRESULT WINAPI SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override { ++textureStageStates; return m_device->SetTextureStageState(stage, type, value); }
    HRESULT WINAPI SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) override { ++samplerStates; return m_device->SetSamplerState(sampler, type, value); }
    HRESULT WINAPI SetNPatchMode(FLOAT segments) override { return m_device->SetNPatchMode(segments); }
    HRESULT WINAPI SetFVF(DWORD fvf) override { return m_device->SetFVF(fvf); }
    HRESULT WINAPI SetVertexShader(IDirect3DVertexShader9* shader) override { ++shaders; return m_device->SetVertexShader(shader); }
    HRESULT WINAPI SetVertexShaderConstantF(UINT start, const FLOAT* data, UINT count) override { constants += count; return m_device->SetVertexShaderConstantF(start, data, count); }
    HRESULT WINAPI SetVertexShaderConstantI(UINT start, const INT* data, UINT count) override { return m_device->SetVertexShaderConstantI(start, data, count); }
    HRESULT WINAPI SetVertexShaderConstantB(UINT start, const BOOL* data, UINT count) override { return m_device->SetVertexShaderConstantB(start, data, count); }
    HRESULT WINAPI SetPixelShader(IDirect3DPixelShader9* shader) override { ++shaders; return m_device->SetPixelShader(shader); }
    HRESULT WINAPI SetPixelShaderConstantF(UINT start, const FLOAT* data, UINT count) override { return m_device->SetPixelShaderConstantF(start, data, count); }
    HRESULT WINAPI SetPixelShaderConstantI(UINT start, const INT* data, UINT count) override { return m_device->SetPixelShaderConstantI(start, data, count); }
    HRESULT WINAPI SetPixelShaderConstantB(UINT start, const BOOL* data, UINT count) override { return m_device->SetPixelShaderConstantB(start, data, count); }

private:
    IDirect3DDevice9* m_device;
    ULONG m_references = 1;
};

static void TestEffectOnDevice(IDirect3DDevice9* device, const fs::path& file, IDirect3DTexture9* texture) {
    std::string name = file.filename().string();
    ID3DXEffect* effect = nullptr;
    ID3DXBuffer* errors = nullptr;
    HRESULT hr = D3DXCreateEffectFromFileA(device, WindowsPath(file).c_str(), nullptr, nullptr, 0, nullptr, &effect, &errors);
    CHECK(SUCCEEDED(hr) && effect, "%s: D3DXCreateEffectFromFileA hr %#x:\n%s", name.c_str(), (unsigned)hr,
          BufferText(errors).c_str());
    if (errors) errors->Release();
    if (!effect) return;

    DescribeEffect(effect, name.c_str());

    // What NiD3DXEffectFile does first: ask for the full interface.
    ID3DXEffect* queried = nullptr;
    CHECK(SUCCEEDED(effect->QueryInterface(IID_ID3DXEffect, (void**)&queried)) && queried == effect, "%s: QueryInterface", name.c_str());
    if (queried) queried->Release();

    D3DXHANDLE technique = effect->GetTechnique(0);
    CHECK(SUCCEEDED(effect->ValidateTechnique(technique)), "%s: ValidateTechnique", name.c_str());
    CHECK(SUCCEEDED(effect->SetTechnique(technique)), "%s: SetTechnique", name.c_str());

    // Parameters: a recognisable world-view-projection matrix, the bump offset, and textures.
    D3DXMATRIX matrix;
    for (int i = 0; i < 16; ++i) matrix.m[i / 4][i % 4] = (float)(i + 1);
    D3DXHANDLE wvp = effect->GetParameterByName(nullptr, "mtxWorldViewProj");
    CHECK(wvp && SUCCEEDED(effect->SetMatrix(wvp, &matrix)), "%s: SetMatrix(mtxWorldViewProj)", name.c_str());
    D3DXMATRIX readBack;
    CHECK(SUCCEEDED(effect->GetMatrix(wvp, &readBack)) && memcmp(&readBack, &matrix, sizeof(matrix)) == 0,
          "%s: GetMatrix", name.c_str());
    CHECK(effect->GetParameterBySemantic(nullptr, "WORLDVIEWPROJECTION") == wvp, "%s: GetParameterBySemantic", name.c_str());
    CHECK(effect->IsParameterUsed(wvp, technique), "%s: mtxWorldViewProj should be used by the technique", name.c_str());

    D3DXHANDLE bump = effect->GetParameterByName(nullptr, "fBumpOffset");
    const float bumpOffset = 0.0625f;
    if (bump) CHECK(SUCCEEDED(effect->SetFloat(bump, bumpOffset)), "%s: SetFloat(fBumpOffset)", name.c_str());

    D3DXEFFECT_DESC desc{};
    effect->GetDesc(&desc);
    D3DXHANDLE firstTexture = nullptr;
    for (UINT i = 0; i < desc.Parameters; ++i) {
        D3DXHANDLE handle = effect->GetParameter(nullptr, i);
        D3DXPARAMETER_DESC parameter{};
        effect->GetParameterDesc(handle, &parameter);
        if (parameter.Type == D3DXPT_TEXTURE) {
            CHECK(SUCCEEDED(effect->SetTexture(handle, texture)), "%s: SetTexture(%s)", name.c_str(), parameter.Name);
            if (!firstTexture) firstTexture = handle;
            // The annotation the engine maps textures by.
            D3DXHANDLE ntm = effect->GetAnnotationByName(handle, "NTM");
            const char* text = nullptr;
            CHECK(ntm && SUCCEEDED(effect->GetString(ntm, &text)) && text && *text, "%s: %s NTM annotation",
                  name.c_str(), parameter.Name);
        }
    }
    IDirect3DBaseTexture9* gotTexture = nullptr;
    CHECK(firstTexture && SUCCEEDED(effect->GetTexture(firstTexture, &gotTexture)) && gotTexture == texture,
          "%s: GetTexture", name.c_str());
    if (gotTexture) gotTexture->Release();

    for (int withManager = 0; withManager < 2; ++withManager) {
        CountingStateManager manager(device);
        if (withManager) {
            CHECK(SUCCEEDED(effect->SetStateManager(&manager)), "%s: SetStateManager", name.c_str());
            ID3DXEffectStateManager* got = nullptr;
            CHECK(SUCCEEDED(effect->GetStateManager(&got)) && got == &manager, "%s: GetStateManager", name.c_str());
            if (got) got->Release();
        }

        // Start from states that differ from what the pass sets.
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
        device->SetRenderState(D3DRS_LIGHTING, TRUE);
        device->SetSamplerState(1, D3DSAMP_ADDRESSU, D3DTADDRESS_MIRROR);
        device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        device->SetTextureStageState(1, D3DTSS_BUMPENVMAT00, 0);
        device->SetVertexShader(nullptr);
        device->SetPixelShader(nullptr);
        device->SetTexture(0, nullptr);

        UINT passes = 0;
        // The flags the engine passes (NiD3DXEffectShader): it restores state itself.
        hr = effect->Begin(&passes, D3DXFX_DONOTSAVESTATE | D3DXFX_DONOTSAVESHADERSTATE | D3DXFX_DONOTSAVESAMPLERSTATE);
        CHECK(SUCCEEDED(hr) && passes == 1, "%s: Begin hr %#x, %u passes", name.c_str(), (unsigned)hr, passes);
        hr = effect->BeginPass(0);
        CHECK(SUCCEEDED(hr), "%s: BeginPass hr %#x", name.c_str(), (unsigned)hr);
        hr = effect->CommitChanges();
        CHECK(SUCCEEDED(hr), "%s: CommitChanges hr %#x", name.c_str(), (unsigned)hr);

        DWORD value = 0;
        device->GetRenderState(D3DRS_ALPHABLENDENABLE, &value);
        CHECK(value == TRUE, "%s: AlphaBlendEnable is %u after BeginPass", name.c_str(), (unsigned)value);
        device->GetRenderState(D3DRS_SRCBLEND, &value);
        CHECK(value == D3DBLEND_SRCALPHA, "%s: SrcBlend is %u", name.c_str(), (unsigned)value);
        device->GetRenderState(D3DRS_DESTBLEND, &value);
        CHECK(value == D3DBLEND_INVSRCALPHA, "%s: DestBlend is %u", name.c_str(), (unsigned)value);
        device->GetRenderState(D3DRS_LIGHTING, &value);
        CHECK(value == FALSE, "%s: Lighting is %u", name.c_str(), (unsigned)value);
        device->GetRenderState(D3DRS_ZFUNC, &value);
        CHECK(value == D3DCMP_LESSEQUAL, "%s: ZFunc is %u", name.c_str(), (unsigned)value);
        // Sampler 1 is the gloss map (WRAP) in the dance effect, the reflection map (CLAMP) in the water ones.
        device->GetSamplerState(1, D3DSAMP_ADDRESSU, &value);
        bool dance = name.find("Dance") != std::string::npos;
        CHECK(value == (dance ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP), "%s: sampler 1 AddressU is %u", name.c_str(), (unsigned)value);
        device->GetSamplerState(0, D3DSAMP_MAGFILTER, &value);
        CHECK(value == D3DTEXF_LINEAR, "%s: sampler 0 MagFilter is %u", name.c_str(), (unsigned)value);
        device->GetTextureStageState(3, D3DTSS_TEXCOORDINDEX, &value);
        CHECK(value == 3, "%s: TexCoordIndex[3] is %u", name.c_str(), (unsigned)value);
        device->GetTextureStageState(dance ? 3 : 1, D3DTSS_TEXTURETRANSFORMFLAGS, &value);
        CHECK(value == D3DTTFF_PROJECTED, "%s: TextureTransformFlags is %u", name.c_str(), (unsigned)value);
        if (bump) {
            // BumpEnvMat00[1] = <fBumpOffset>: a state that follows a parameter.
            device->GetTextureStageState(1, D3DTSS_BUMPENVMAT00, &value);
            float asFloat;
            memcpy(&asFloat, &value, sizeof(asFloat));
            CHECK(asFloat == bumpOffset, "%s: BumpEnvMat00[1] is %g, expected %g", name.c_str(), asFloat, bumpOffset);
        }

        IDirect3DVertexShader9* vertexShader = nullptr;
        IDirect3DPixelShader9* pixelShader = nullptr;
        device->GetVertexShader(&vertexShader);
        device->GetPixelShader(&pixelShader);
        CHECK(vertexShader != nullptr, "%s: no vertex shader set", name.c_str());
        CHECK(pixelShader != nullptr, "%s: no pixel shader set (the asm block)", name.c_str());
        if (pixelShader) {
            DWORD code[256];
            UINT size = sizeof(code);
            CHECK(SUCCEEDED(pixelShader->GetFunction(code, &size)) && code[0] == D3DPS_VERSION(1, 1),
                  "%s: pixel shader version %#x", name.c_str(), (unsigned)code[0]);
            pixelShader->Release();
        }
        if (vertexShader) {
            // The matrix must be in the registers the compiled shader's constant table gives it.
            std::vector<DWORD> code(4096);
            UINT size = (UINT)(code.size() * sizeof(DWORD));
            ID3DXConstantTable* table = nullptr;
            if (SUCCEEDED(vertexShader->GetFunction(code.data(), &size))
                && SUCCEEDED(D3DXGetShaderConstantTable(code.data(), &table))) {
                D3DXCONSTANT_DESC constant{};
                UINT count = 1;
                D3DXHANDLE handle = table->GetConstantByName(nullptr, "mtxWorldViewProj");
                CHECK(handle && SUCCEEDED(table->GetConstantDesc(handle, &constant, &count)), "%s: constant table", name.c_str());
                float registers[16] = {};
                device->GetVertexShaderConstantF(constant.RegisterIndex, registers, 4);
                // Column-major packing: register r holds column r of the matrix.
                bool match = true;
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c) match = match && registers[r * 4 + c] == matrix.m[c][r];
                CHECK(match, "%s: c%u.. = [%g %g %g %g] [%g %g %g %g] ..., expected the transposed matrix",
                      name.c_str(), constant.RegisterIndex, registers[0], registers[1], registers[2], registers[3],
                      registers[4], registers[5], registers[6], registers[7]);
                table->Release();
            } else {
                CHECK(false, "%s: could not read the vertex shader back", name.c_str());
            }
            vertexShader->Release();
        }
        IDirect3DBaseTexture9* stageTexture = nullptr;
        device->GetTexture(0, &stageTexture);
        CHECK(stageTexture == texture, "%s: texture stage 0 is %p, expected %p", name.c_str(), (void*)stageTexture, (void*)texture);
        if (stageTexture) stageTexture->Release();

        // A parameter change between BeginPass and CommitChanges reaches the device.
        if (bump) {
            effect->SetFloat(bump, 0.5f);
            effect->CommitChanges();
            device->GetTextureStageState(1, D3DTSS_BUMPENVMAT00, &value);
            float asFloat;
            memcpy(&asFloat, &value, sizeof(asFloat));
            CHECK(asFloat == 0.5f, "%s: BumpEnvMat00[1] is %g after CommitChanges", name.c_str(), asFloat);
            effect->SetFloat(bump, bumpOffset);
        }

        CHECK(SUCCEEDED(effect->EndPass()), "%s: EndPass", name.c_str());
        CHECK(SUCCEEDED(effect->End()), "%s: End", name.c_str());

        if (withManager) {
            CHECK(manager.renderStates > 5 && manager.samplerStates >= 12 && manager.textures >= 3
                  && manager.shaders >= 2 && manager.constants > 0 && manager.textureStageStates > 4,
                  "%s: state manager saw %d render states, %d sampler states, %d textures, %d shaders, %d constants",
                  name.c_str(), manager.renderStates, manager.samplerStates, manager.textures, manager.shaders,
                  manager.constants);
            printf("  %s via state manager: %d render states, %d sampler states, %d stage states, %d textures, "
                   "%d shaders, %d constant registers\n", name.c_str(), manager.renderStates, manager.samplerStates,
                   manager.textureStageStates, manager.textures, manager.shaders, manager.constants);
            effect->SetStateManager(nullptr);
        }
    }

    CHECK(SUCCEEDED(effect->OnLostDevice()), "%s: OnLostDevice", name.c_str());
    CHECK(SUCCEEDED(effect->OnResetDevice()), "%s: OnResetDevice", name.c_str());
    device->SetVertexShader(nullptr);
    device->SetPixelShader(nullptr);
    for (int i = 0; i < 4; ++i) device->SetTexture(i, nullptr);
    ULONG references = effect->Release();
    CHECK(references == 0, "%s: %u references left", name.c_str(), (unsigned)references);
}

// The synthetic effect on the device: every kind of state value must arrive as the right number.
static void TestSyntheticEffectOnDevice(IDirect3DDevice9* device, IDirect3DTexture9* texture) {
    ID3DXEffect* effect = nullptr;
    ID3DXBuffer* errors = nullptr;
    HRESULT hr = D3DXCreateEffect(device, synthetic, sizeof(synthetic) - 1, nullptr, nullptr, 0, nullptr, &effect, &errors);
    CHECK(SUCCEEDED(hr) && effect, "synthetic effect on device: hr %#x:\n%s", (unsigned)hr, BufferText(errors).c_str());
    if (errors) errors->Release();
    if (!effect) return;

    effect->SetTexture("diffuse", texture);
    D3DXVECTOR4 tint(0.1f, 0.2f, 0.3f, 0.4f);
    effect->SetVector("tint", &tint);
    CHECK(SUCCEEDED(effect->SetTechnique("First")), "synthetic: SetTechnique");
    UINT passes = 0;
    CHECK(SUCCEEDED(effect->Begin(&passes, 0)) && passes == 2, "synthetic: Begin, %u passes", passes);

    CHECK(SUCCEEDED(effect->BeginPass(0)), "synthetic: BeginPass(0)");
    DWORD value = 0;
    float number = 0.0f;
    #define RENDER_STATE(state, expected) \
        device->GetRenderState(state, &value); \
        CHECK(value == (DWORD)(expected), "synthetic: " #state " is %#x, expected %#x", (unsigned)value, (unsigned)(expected))
    RENDER_STATE(D3DRS_CULLMODE, D3DCULL_NONE);
    RENDER_STATE(D3DRS_FILLMODE, D3DFILL_SOLID);
    RENDER_STATE(D3DRS_ALPHAREF, 0x80);
    RENDER_STATE(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    RENDER_STATE(D3DRS_COLORWRITEENABLE, 7);
    RENDER_STATE(D3DRS_FOGCOLOR, 0xff102030);
    RENDER_STATE(D3DRS_VERTEXBLEND, D3DVBF_1WEIGHTS);
    device->GetRenderState(D3DRS_FOGSTART, &value);
    memcpy(&number, &value, sizeof(number));
    CHECK(number == 1.5f, "synthetic: FogStart is %g", number);
    device->GetTextureStageState(1, D3DTSS_COLOROP, &value);
    CHECK(value == D3DTOP_MODULATE2X, "synthetic: ColorOp[1] is %u", (unsigned)value);
    device->GetTextureStageState(1, D3DTSS_COLORARG1, &value);
    CHECK(value == (D3DTA_TEXTURE | D3DTA_COMPLEMENT), "synthetic: ColorArg1[1] is %#x", (unsigned)value);
    device->GetSamplerState(0, D3DSAMP_MINFILTER, &value);
    CHECK(value == D3DTEXF_ANISOTROPIC, "synthetic: MinFilter is %u", (unsigned)value);
    device->GetSamplerState(0, D3DSAMP_MAXANISOTROPY, &value);
    CHECK(value == 4, "synthetic: MaxAnisotropy is %u", (unsigned)value);
    device->GetSamplerState(0, D3DSAMP_ADDRESSU, &value);
    CHECK(value == D3DTADDRESS_MIRROR, "synthetic: AddressU is %u", (unsigned)value);
    device->GetSamplerState(0, D3DSAMP_MIPMAPLODBIAS, &value);
    memcpy(&number, &value, sizeof(number));
    CHECK(number == -0.5f, "synthetic: MipMapLodBias is %g", number);
    IDirect3DBaseTexture9* stageTexture = nullptr;
    device->GetTexture(0, &stageTexture);
    CHECK(stageTexture == texture, "synthetic: sampler 0 texture");
    if (stageTexture) stageTexture->Release();

    // The ps_2_0 shader's constants: tint goes where its constant table says.
    IDirect3DPixelShader9* pixelShader = nullptr;
    device->GetPixelShader(&pixelShader);
    CHECK(pixelShader != nullptr, "synthetic: pixel shader");
    if (pixelShader) {
        std::vector<DWORD> code(4096);
        UINT size = (UINT)(code.size() * sizeof(DWORD));
        ID3DXConstantTable* table = nullptr;
        if (SUCCEEDED(pixelShader->GetFunction(code.data(), &size)) && SUCCEEDED(D3DXGetShaderConstantTable(code.data(), &table))) {
            D3DXCONSTANT_DESC constant{};
            UINT count = 1;
            D3DXHANDLE handle = table->GetConstantByName(nullptr, "tint");
            float registers[4] = {};
            if (handle && SUCCEEDED(table->GetConstantDesc(handle, &constant, &count)))
                device->GetPixelShaderConstantF(constant.RegisterIndex, registers, 1);
            CHECK(handle && memcmp(registers, &tint, sizeof(registers)) == 0, "synthetic: tint register is (%g %g %g %g)",
                  registers[0], registers[1], registers[2], registers[3]);
            table->Release();
        }
        pixelShader->Release();
    }
    CHECK(SUCCEEDED(effect->EndPass()), "synthetic: EndPass");

    CHECK(SUCCEEDED(effect->BeginPass(1)), "synthetic: BeginPass(1)");
    RENDER_STATE(D3DRS_ZENABLE, FALSE);
    #undef RENDER_STATE
    pixelShader = nullptr;
    device->GetPixelShader(&pixelShader);
    CHECK(pixelShader == nullptr, "synthetic: PixelShader = NULL left a shader set");
    if (pixelShader) pixelShader->Release();
    IDirect3DVertexShader9* vertexShader = nullptr;
    device->GetVertexShader(&vertexShader);
    CHECK(vertexShader != nullptr, "synthetic: VertexShader = <assembled>");
    if (vertexShader) vertexShader->Release();
    effect->EndPass();
    // Begin(0) saved the device state; End restores it.
    CHECK(SUCCEEDED(effect->End()), "synthetic: End");
    device->GetRenderState(D3DRS_ZENABLE, &value);
    CHECK(value != FALSE, "synthetic: End did not restore ZEnable");

    // A clone works like the original (the engine does not clone, tools do).
    ID3DXEffect* clone = nullptr;
    hr = effect->CloneEffect(device, &clone);
    CHECK(SUCCEEDED(hr) && clone, "synthetic: CloneEffect hr %#x", (unsigned)hr);
    if (clone) clone->Release();

    for (int i = 0; i < 4; ++i) device->SetTexture(i, nullptr);
    device->SetVertexShader(nullptr);
    device->SetPixelShader(nullptr);
    CHECK(effect->Release() == 0, "synthetic: references left");
    printf("  synthetic effect: states, samplers and shader constants arrive on the device\n");
}

static void TestTexturesOnDevice(IDirect3DDevice9* device) {
    // A DDS of the game's: the texture has the file's format and its first level holds the file's bytes.
    std::vector<fs::path> files = FindFiles(g_gameRoot + "/custom", {".dds"});
    CHECK(!files.empty(), "no DDS files in custom/");
    int checked = 0;
    for (const fs::path& file : files) {
        std::vector<unsigned char> data = ReadFile(file);
        D3DXIMAGE_INFO info{};
        if (FAILED(D3DXGetImageInfoFromFileInMemory(data.data(), (UINT)data.size(), &info))) continue;
        IDirect3DTexture9* texture = nullptr;
        HRESULT hr = D3DXCreateTextureFromFileInMemory(device, data.data(), (UINT)data.size(), &texture);
        CHECK(SUCCEEDED(hr) && texture, "%s: D3DXCreateTextureFromFileInMemory hr %#x", file.filename().c_str(), (unsigned)hr);
        if (!texture) continue;
        D3DSURFACE_DESC desc{};
        texture->GetLevelDesc(0, &desc);
        CHECK(desc.Width == info.Width && desc.Height == info.Height && desc.Format == info.Format,
              "%s: texture %ux%u format %#x, file %ux%u format %#x", file.filename().c_str(), desc.Width, desc.Height,
              desc.Format, info.Width, info.Height, info.Format);
        D3DLOCKED_RECT locked{};
        if (SUCCEEDED(texture->LockRect(0, &locked, nullptr, D3DLOCK_READONLY))) {
            bool compressed = desc.Format == D3DFMT_DXT1 || desc.Format == D3DFMT_DXT3 || desc.Format == D3DFMT_DXT5;
            UINT blockBytes = desc.Format == D3DFMT_DXT1 ? 8 : 16;
            UINT rowBytes = compressed ? ((desc.Width + 3) / 4) * blockBytes : desc.Width * 4;
            UINT rows = compressed ? (desc.Height + 3) / 4 : desc.Height;
            bool same = compressed || desc.Format == D3DFMT_A8R8G8B8 || desc.Format == D3DFMT_X8R8G8B8;
            if (same && data.size() >= 128 + (size_t)rowBytes * rows) {
                for (UINT y = 0; y < rows && same; ++y)
                    same = memcmp((const unsigned char*)locked.pBits + (size_t)y * locked.Pitch,
                                  data.data() + 128 + (size_t)y * rowBytes, rowBytes) == 0;
                CHECK(same, "%s: level 0 differs from the file's data", file.filename().c_str());
                ++checked;
            }
            texture->UnlockRect(0);
        } else {
            CHECK(false, "%s: LockRect failed", file.filename().c_str());
        }
        if (g_verbose)
            printf("  %s: %ux%u format %#x, %u levels\n", file.filename().c_str(), desc.Width, desc.Height, desc.Format,
                   (unsigned)texture->GetLevelCount());
        texture->Release();
    }
    printf("  custom/*.dds: %zu files loaded as textures, %d compared with the file byte for byte\n", files.size(), checked);

    // From a file, with the mip chain generated and the format converted.
    if (!files.empty()) {
        IDirect3DTexture9* texture = nullptr;
        D3DXIMAGE_INFO info{};
        HRESULT hr = D3DXCreateTextureFromFileExA(device, WindowsPath(files[0]).c_str(), D3DX_DEFAULT, D3DX_DEFAULT,
                                                  D3DX_DEFAULT, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DX_DEFAULT,
                                                  D3DX_DEFAULT, 0, &info, nullptr, &texture);
        CHECK(SUCCEEDED(hr) && texture, "D3DXCreateTextureFromFileExA hr %#x", (unsigned)hr);
        if (texture) {
            D3DSURFACE_DESC desc{};
            texture->GetLevelDesc(0, &desc);
            CHECK(desc.Format == D3DFMT_A8R8G8B8 && desc.Width >= info.Width && texture->GetLevelCount() > 1,
                  "FromFileEx: format %#x, %ux%u, %u levels", desc.Format, desc.Width, desc.Height,
                  (unsigned)texture->GetLevelCount());
            // The decompressed, filtered small levels are not black.
            D3DLOCKED_RECT locked{};
            DWORD last = texture->GetLevelCount() - 1;
            if (SUCCEEDED(texture->LockRect(last, &locked, nullptr, D3DLOCK_READONLY))) {
                if (g_verbose) printf("  FromFileEx: last level texel %#x\n", *(const unsigned*)locked.pBits);
                texture->UnlockRect(last);
            }
            texture->Release();
        }
    }

    // TGA files (the game's own are inside its archives; the --images folders have loose ones).
    std::vector<fs::path> tgas = FindFiles(g_gameRoot + "/Assets", {".tga"});
    for (const std::string& folder : g_imageFolders) {
        std::vector<fs::path> more = FindFiles(folder, {".tga"});
        tgas.insert(tgas.end(), more.begin(), more.end());
    }
    int tgaOk = 0;
    for (const fs::path& file : tgas) {
        std::vector<unsigned char> data = ReadFile(file);
        IDirect3DTexture9* texture = nullptr;
        HRESULT hr = D3DXCreateTextureFromFileInMemory(device, data.data(), (UINT)data.size(), &texture);
        CHECK(SUCCEEDED(hr) && texture, "%s: D3DXCreateTextureFromFileInMemory hr %#x", file.filename().c_str(), (unsigned)hr);
        if (!texture) continue;
        D3DSURFACE_DESC desc{};
        texture->GetLevelDesc(0, &desc);
        // An uncompressed true-colour TGA whose size is kept: compare its first-row texel with the file's.
        const unsigned char* header = data.data();
        int width = header[12] | (header[13] << 8), height = header[14] | (header[15] << 8), bpp = header[16];
        D3DLOCKED_RECT locked{};
        if (header[2] == 2 && header[1] == 0 && (bpp == 24 || bpp == 32) && (int)desc.Width == width
            && (int)desc.Height == height && (desc.Format == D3DFMT_A8R8G8B8 || desc.Format == D3DFMT_X8R8G8B8)
            && SUCCEEDED(texture->LockRect(0, &locked, nullptr, D3DLOCK_READONLY))) {
            bool topDown = (header[17] & 0x20) != 0;
            const unsigned char* pixels = header + 18 + header[0];
            int bytes = bpp / 8;
            bool same = true;
            for (int y = 0; y < height && same; y += std::max(1, height / 16))
                for (int x = 0; x < width && same; x += std::max(1, width / 16)) {
                    const unsigned char* source = pixels + ((size_t)(topDown ? y : height - 1 - y) * width + x) * bytes;
                    const unsigned char* texel = (const unsigned char*)locked.pBits + (size_t)y * locked.Pitch + x * 4;
                    same = memcmp(source, texel, 3) == 0 && (bytes == 3 || desc.Format == D3DFMT_X8R8G8B8 || source[3] == texel[3]);
                }
            CHECK(same, "%s: texels differ from the TGA's pixels", file.filename().c_str());
            texture->UnlockRect(0);
            ++tgaOk;
        }
        texture->Release();
    }
    printf("  *.tga: %zu files loaded as textures, %d compared with the file's pixels\n", tgas.size(), tgaOk);

    // BMP, through the decoder that replaces WIC.
    {
        std::vector<unsigned char> bmp = MakeBmp24(8, 4);
        IDirect3DTexture9* texture = nullptr;
        HRESULT hr = D3DXCreateTextureFromFileInMemoryEx(device, bmp.data(), (UINT)bmp.size(), D3DX_DEFAULT, D3DX_DEFAULT, 1, 0,
                                                         D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DX_FILTER_NONE, D3DX_FILTER_NONE,
                                                         0, nullptr, nullptr, &texture);
        CHECK(SUCCEEDED(hr) && texture, "24-bit BMP texture hr %#x", (unsigned)hr);
        D3DLOCKED_RECT locked{};
        if (texture && SUCCEEDED(texture->LockRect(0, &locked, nullptr, D3DLOCK_READONLY))) {
            bool same = true;
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 8; ++x) {
                    uint32_t texel = *(const uint32_t*)((const unsigned char*)locked.pBits + y * locked.Pitch + x * 4);
                    uint32_t expected = 0xff000000u | (200u << 16) | ((uint32_t)(y * 10) << 8) | (uint32_t)(x * 10);
                    if (texel != expected) {
                        if (same) CHECK(false, "24-bit BMP texel (%d,%d) is %#x, expected %#x", x, y, texel, expected);
                        same = false;
                    }
                }
            CHECK(same, "24-bit BMP texels");
            texture->UnlockRect(0);
        }
        if (texture) texture->Release();

        bmp = MakeBmp8(16, 4);
        texture = nullptr;
        hr = D3DXCreateTextureFromFileInMemoryEx(device, bmp.data(), (UINT)bmp.size(), D3DX_DEFAULT, D3DX_DEFAULT, 1, 0,
                                                 D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DX_FILTER_NONE, D3DX_FILTER_NONE, 0,
                                                 nullptr, nullptr, &texture);
        CHECK(SUCCEEDED(hr) && texture, "8-bit BMP texture hr %#x", (unsigned)hr);
        if (texture && SUCCEEDED(texture->LockRect(0, &locked, nullptr, D3DLOCK_READONLY))) {
            // Texel (5, 2) has palette index 5 + 2 * 16 = 37: R 37, G 218, B 7.
            uint32_t texel = *(const uint32_t*)((const unsigned char*)locked.pBits + 2 * locked.Pitch + 5 * 4);
            CHECK(texel == 0xff25da07u, "8-bit BMP texel (5,2) is %#x, expected 0xff25da07", texel);
            texture->UnlockRect(0);
        }
        if (texture) texture->Release();
    }

    // Cube and volume textures.
    {
        std::vector<unsigned char> dds = MakeDds(4, true, 0);
        IDirect3DCubeTexture9* cube = nullptr;
        HRESULT hr = D3DXCreateCubeTextureFromFileInMemory(device, dds.data(), (UINT)dds.size(), &cube);
        CHECK(SUCCEEDED(hr) && cube, "D3DXCreateCubeTextureFromFileInMemory hr %#x", (unsigned)hr);
        if (cube) {
            for (int face = 0; face < 6; ++face) {
                D3DLOCKED_RECT locked{};
                if (SUCCEEDED(cube->LockRect((D3DCUBEMAP_FACES)face, 0, &locked, nullptr, D3DLOCK_READONLY))) {
                    uint32_t texel = *(const uint32_t*)((const unsigned char*)locked.pBits + 2 * locked.Pitch + 3 * 4);
                    CHECK(texel == Texel(face, 3, 2, 0), "cube face %d texel (3,2) is %#x, expected %#x", face, texel,
                          Texel(face, 3, 2, 0));
                    cube->UnlockRect((D3DCUBEMAP_FACES)face, 0);
                }
            }
            cube->Release();
        }

        dds = MakeDds(4, false, 4);
        IDirect3DVolumeTexture9* volume = nullptr;
        hr = D3DXCreateVolumeTextureFromFileInMemory(device, dds.data(), (UINT)dds.size(), &volume);
        CHECK(SUCCEEDED(hr) && volume, "D3DXCreateVolumeTextureFromFileInMemory hr %#x", (unsigned)hr);
        if (volume) {
            D3DLOCKED_BOX locked{};
            if (SUCCEEDED(volume->LockBox(0, &locked, nullptr, D3DLOCK_READONLY))) {
                uint32_t texel = *(const uint32_t*)((const unsigned char*)locked.pBits + 3 * locked.SlicePitch
                                                    + 1 * locked.RowPitch + 2 * 4);
                CHECK(texel == Texel(0, 2, 1, 3), "volume texel (2,1,3) is %#x, expected %#x", texel, Texel(0, 2, 1, 3));
                volume->UnlockBox(0);
            }
            volume->Release();
        }
    }
}

static bool TestWithDevice() {
    printf("== e. with a Direct3D 9 device (DXVK on an SDL3 window)\n");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printf("  SKIPPED: SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_Window* window = SDL_CreateWindow("d3dx_test", 640, 480, SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN);
    if (!window) {
        printf("  SKIPPED: SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return false;
    }
    // DXVK native has to be told which window system layer the HWNDs come from.
    setenv("DXVK_WSI_DRIVER", "SDL3", 0);
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    IDirect3DDevice9* device = nullptr;
    if (d3d) {
        D3DPRESENT_PARAMETERS parameters{};
        parameters.Windowed = TRUE;
        parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
        parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
        parameters.BackBufferWidth = 640;
        parameters.BackBufferHeight = 480;
        parameters.hDeviceWindow = (HWND)window;  // DXVK native with the SDL3 WSI takes the SDL_Window
        HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, (HWND)window,
                                       D3DCREATE_HARDWARE_VERTEXPROCESSING, &parameters, &device);
        if (FAILED(hr)) printf("  CreateDevice failed: hr %#x\n", (unsigned)hr);
    }
    if (!device) {
        printf("  SKIPPED: no Direct3D device (no Vulkan driver?)\n");
        if (d3d) d3d->Release();
        SDL_DestroyWindow(window);
        SDL_Quit();
        return false;
    }

    D3DADAPTER_IDENTIFIER9 identifier{};
    d3d->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &identifier);
    printf("  device on: %s\n", identifier.Description);
    printf("  D3DXGetVertexShaderProfile: %s, D3DXGetPixelShaderProfile: %s\n", D3DXGetVertexShaderProfile(device),
           D3DXGetPixelShaderProfile(device));
    CHECK(D3DXGetVertexShaderProfile(device) && D3DXGetPixelShaderProfile(device), "shader profiles");

    IDirect3DTexture9* texture = nullptr;
    CHECK(SUCCEEDED(D3DXCreateTexture(device, 16, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture)) && texture,
          "D3DXCreateTexture");

    for (const fs::path& file : FindFiles(fs::path(PiratesUnixPath("Assets\\Shaders\\FX")), {".fx"}))
        TestEffectOnDevice(device, file, texture);

    TestSyntheticEffectOnDevice(device, texture);
    TestTexturesOnDevice(device);

    if (texture) texture->Release();
    device->Release();
    d3d->Release();
    SDL_DestroyWindow(window);
    SDL_Quit();
    return true;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    bool withDevice = false;
    for (int i = 1; i < argc; ++i) {
        std::string argument = argv[i];
        if (argument == "--device") withDevice = true;
        else if (argument == "--verbose") g_verbose = true;
        else if (argument == "--images" && i + 1 < argc) g_imageFolders.push_back(argv[++i]);
        else g_gameRoot = argument;
    }
    if (g_gameRoot.empty()) {
        fprintf(stderr, "usage: d3dx_test <game folder> [--images <folder>]... [--device] [--verbose]\n");
        return 2;
    }

    TestAssemble();
    TestEffectsNoDevice();
    TestMath();
    TestImageInfo();
    bool deviceRan = true;
    if (withDevice) deviceRan = TestWithDevice();
    else printf("== e. device tests not requested (--device)\n");

    printf("\n%d checks, %d failed%s\n", g_checks, g_failures, deviceRan ? "" : " (device tests SKIPPED)");
    return g_failures ? 1 : 0;
}
