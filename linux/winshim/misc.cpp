// The small remainder: the registry, the shell, COM, the version resource and the RIFF reader of winmm.
#include <windows.h>

#include <dxdiag.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <shlobj.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>

#include "build_version.h"
#include "winshim.h"

// The class and interface ids the game names (it finds none of the classes: CoCreateInstance below).
extern "C" const GUID CLSID_ShellLink = {0x00021401, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
extern "C" const GUID IID_IShellLinkA = {0x000214ee, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
extern "C" const GUID CLSID_DxDiagProvider = {0xa65b8071, 0x3bfe, 0x4213, {0x9a, 0x5b, 0x49, 0x1d, 0xa4, 0x46, 0x1c, 0xa7}};
extern "C" const GUID IID_IDxDiagProvider = {0x9c6b4cb0, 0x23f8, 0x49cc, {0xa3, 0xed, 0x45, 0xa5, 0x50, 0x00, 0xa6, 0xd2}};

// ---- The registry: there is none. The game reads it for the web browser and writes the saved game file type.

LSTATUS WINAPI RegOpenKeyExA(HKEY, LPCSTR, DWORD, REGSAM, PHKEY) {
    return ERROR_FILE_NOT_FOUND;
}

LSTATUS WINAPI RegCreateKeyExA(HKEY, LPCSTR, DWORD, LPSTR, DWORD, REGSAM, LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD) {
    return ERROR_ACCESS_DENIED;
}

LSTATUS WINAPI RegQueryValueExA(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD) {
    return ERROR_FILE_NOT_FOUND;
}

LSTATUS WINAPI RegSetValueExA(HKEY, LPCSTR, DWORD, DWORD, const BYTE*, DWORD) {
    return ERROR_ACCESS_DENIED;
}

LSTATUS WINAPI RegCloseKey(HKEY) {
    return ERROR_SUCCESS;
}

// ---- The shell

static void MakeDirectories(const std::string& path) {
    for (size_t at = 1; at <= path.size(); ++at) {
        if (at == path.size() || path[at] == '/') {
            mkdir(path.substr(0, at).c_str(), 0755);
        }
    }
}

// "My Documents" holds the saved games (My Games\<the game folder's name>\). PIRATES64_DOCUMENTS names it;
// otherwise it is $XDG_DATA_HOME/pirates64/Documents.
BOOL WINAPI SHGetSpecialFolderPathA(HWND, LPSTR out, INT, BOOL) {
    std::string path;
    const char* documents = getenv("PIRATES64_DOCUMENTS");
    if (documents != NULL && documents[0] != '\0') {
        path = documents;
    } else {
        const char* data = getenv("XDG_DATA_HOME");
        const char* home = getenv("HOME");
        path = data != NULL && data[0] != '\0' ? std::string(data) : std::string(home != NULL ? home : ".") + "/.local/share";
        path += "/pirates64/Documents";
    }
    MakeDirectories(path);
    snprintf(out, MAX_PATH, "%s", WindowsPath(path).c_str());
    return TRUE;
}

void WINAPI SHChangeNotify(LONG, UINT, LPCVOID, LPCVOID) {
}

// Only ever a web page (the main menu's "Visit the Firaxis website"): the desktop's opener shows it.
HINSTANCE WINAPI ShellExecuteA(HWND, LPCSTR, LPCSTR file, LPCSTR parameters, LPCSTR, INT) {
    const char* target = parameters != NULL && strncmp(parameters, "http", 4) == 0 ? parameters : file;
    if (target == NULL || strncmp(target, "http", 4) != 0) {
        return (HINSTANCE)(INT_PTR)ERROR_FILE_NOT_FOUND;
    }
    pid_t child = fork();
    if (child == 0) {
        if (fork() == 0) {
            execlp("xdg-open", "xdg-open", target, (char*)NULL);
        }
        _exit(0);
    }
    if (child > 0) {
        waitpid(child, NULL, 0);
    }
    return (HINSTANCE)(INT_PTR)33;
}

// ---- COM: no classes (shell shortcuts and DxDiag's memory figure are what the game asks for).

HRESULT WINAPI CoInitialize(LPVOID) {
    return S_OK;
}

void WINAPI CoUninitialize(void) {
}

HRESULT WINAPI CoCreateInstance(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID* object) {
    *object = NULL;
    return REGDB_E_CLASSNOTREG;
}

HRESULT WINAPI CoCreateGuid(GUID* guid) {
    FILE* random = fopen("/dev/urandom", "rb");
    if (random == NULL || fread(guid, sizeof(*guid), 1, random) != 1) {
        static unsigned s_counter;
        memset(guid, 0, sizeof(*guid));
        guid->Data1 = (unsigned)getpid();
        guid->Data2 = (unsigned short)++s_counter;
        guid->Data3 = (unsigned short)GetTickCount();
    }
    if (random != NULL) {
        fclose(random);
    }
    return S_OK;
}

void WINAPI VariantInit(VARIANT* variant) {
    memset(variant, 0, sizeof(*variant));
}

HRESULT WINAPI VariantClear(VARIANT* variant) {
    memset(variant, 0, sizeof(*variant));
    return S_OK;
}

UINT WINAPI SysStringLen(BSTR text) {
    return text != NULL ? ((UINT*)text)[-1] / sizeof(WCHAR) : 0;
}

// ---- The version resource: the build's version, as the Windows exe carries it (the options page shows it).

struct VersionBlock {
    VS_FIXEDFILEINFO fixed;
    WORD translation[2];
    char text[96];
};

DWORD WINAPI GetFileVersionInfoSizeA(LPCSTR, LPDWORD handle) {
    if (handle != NULL) {
        *handle = 0;
    }
    return sizeof(VersionBlock);
}

BOOL WINAPI GetFileVersionInfoA(LPCSTR, DWORD, DWORD size, LPVOID data) {
    if (size < sizeof(VersionBlock)) {
        return FALSE;
    }
    static const WORD s_numbers[4] = {PIRATES_VERSION_NUMBERS};
    VersionBlock* block = (VersionBlock*)data;
    memset(block, 0, sizeof(*block));
    block->fixed.dwSignature = 0xfeef04bd;
    block->fixed.dwFileVersionMS = MAKELONG(s_numbers[1], s_numbers[0]);
    block->fixed.dwFileVersionLS = MAKELONG(s_numbers[3], s_numbers[2]);
    block->fixed.dwProductVersionMS = block->fixed.dwFileVersionMS;
    block->fixed.dwProductVersionLS = block->fixed.dwFileVersionLS;
    block->translation[0] = 0x0409;
    block->translation[1] = 1252;
    snprintf(block->text, sizeof(block->text), "%s", PIRATES_VERSION_TEXT);
    return TRUE;
}

BOOL WINAPI VerQueryValueA(LPCVOID data, LPCSTR query, LPVOID* value, PUINT length) {
    VersionBlock* block = (VersionBlock*)data;
    if (strcmp(query, "\\") == 0) {
        *value = &block->fixed;
        *length = sizeof(block->fixed);
        return TRUE;
    }
    if (strcasecmp(query, "\\VarFileInfo\\Translation") == 0) {
        *value = block->translation;
        *length = sizeof(block->translation);
        return TRUE;
    }
    size_t queryLength = strlen(query);
    if (queryLength > 12 && strcasecmp(query + queryLength - 12, "\\FileVersion") == 0) {
        *value = block->text;
        *length = (UINT)strlen(block->text) + 1;
        return TRUE;
    }
    return FALSE;
}

// ---- mmio: RIFF files, read only (the cue points of the dance music).

struct MmioFile {
    FILE* file;
};

HMMIO WINAPI mmioOpenA(LPSTR name, MMIOINFO*, DWORD) {
    FILE* file = PiratesFopen(name, "rb");
    if (file == NULL) {
        return NULL;
    }
    MmioFile* mmio = new MmioFile;
    mmio->file = file;
    return (HMMIO)mmio;
}

MMRESULT WINAPI mmioClose(HMMIO handle, UINT) {
    MmioFile* mmio = (MmioFile*)handle;
    fclose(mmio->file);
    delete mmio;
    return 0;
}

LONG WINAPI mmioRead(HMMIO handle, HPSTR buffer, LONG count) {
    return (LONG)fread(buffer, 1, (size_t)count, ((MmioFile*)handle)->file);
}

LONG WINAPI mmioSeek(HMMIO handle, LONG offset, INT origin) {
    FILE* file = ((MmioFile*)handle)->file;
    if (fseek(file, offset, origin) != 0) {
        return -1;
    }
    return (LONG)ftell(file);
}

FOURCC WINAPI mmioStringToFOURCCA(LPCSTR text, UINT flags) {
    char code[4] = {' ', ' ', ' ', ' '};
    for (int i = 0; i < 4 && text[i] != '\0'; ++i) {
        code[i] = (flags & MMIO_TOUPPER) != 0 ? (char)toupper((unsigned char)text[i]) : text[i];
    }
    return mmioFOURCC(code[0], code[1], code[2], code[3]);
}

// Moves to the data of the next chunk (of the wanted id or form type when one is asked for), within the parent
// when there is one.
MMRESULT WINAPI mmioDescend(HMMIO handle, LPMMCKINFO chunk, const MMCKINFO* parent, UINT flags) {
    FILE* file = ((MmioFile*)handle)->file;
    FOURCC wantedId = 0;
    FOURCC wantedType = 0;
    if ((flags & MMIO_FINDCHUNK) != 0) {
        wantedId = chunk->ckid;
    } else if ((flags & MMIO_FINDRIFF) != 0) {
        wantedId = FOURCC_RIFF;
        wantedType = chunk->fccType;
    } else if ((flags & MMIO_FINDLIST) != 0) {
        wantedId = FOURCC_LIST;
        wantedType = chunk->fccType;
    }
    long end = -1;
    if (parent != NULL) {
        end = (long)parent->dwDataOffset + (long)parent->cksize;
    }
    for (;;) {
        long position = ftell(file);
        if (end >= 0 && position + 8 > end) {
            return MMIOERR_CHUNKNOTFOUND;
        }
        DWORD header[2];
        if (fread(header, 1, sizeof(header), file) != sizeof(header)) {
            return MMIOERR_CHUNKNOTFOUND;
        }
        FOURCC type = 0;
        long dataOffset = position + 8;
        if (header[0] == FOURCC_RIFF || header[0] == FOURCC_LIST) {
            if (fread(&type, 1, sizeof(type), file) != sizeof(type)) {
                return MMIOERR_CHUNKNOTFOUND;
            }
        }
        if ((wantedId == 0 || header[0] == wantedId) && (wantedType == 0 || type == wantedType)) {
            chunk->ckid = header[0];
            chunk->cksize = header[1];
            chunk->fccType = type;
            chunk->dwDataOffset = (DWORD)dataOffset;
            chunk->dwFlags = 0;
            // The position is left after the form type of a RIFF or LIST chunk, at the data of any other.
            return 0;
        }
        if (fseek(file, dataOffset + (long)((header[1] + 1) & ~1u), SEEK_SET) != 0) {
            return MMIOERR_CHUNKNOTFOUND;
        }
    }
}
