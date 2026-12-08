// The program's entry on Linux: what the Windows exe's startup code and CrashHandler.cpp do there.
//
// The game finds its data beside itself ("Assets\Pak0.FPK" from the exe's folder) and writes Config.ini there. On
// Linux the game's folder is the current directory, or PIRATES_GAME_DIR.
#include <SDL3/SDL.h>

#include <execinfo.h>
#include <signal.h>
#include <unistd.h>

#include <string>

#include "build_version.h"
#include "platform/CrashHandler.h"
#include "winshim.h"

extern std::string g_gameFolder;
void SetCommandLine(int argc, char** argv);
void DestroyHiddenWindow();
int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR commandLine, int show);

const char* GetBuildId() {
    return PIRATES_BUILD_ID;
}

// The Windows build's watchdog writes a report when the picture stops; there is none here.
void NoteFrameForHangWatchdog(void*) {
}

void NoteBusyForHangWatchdog(int) {
}

static void CrashSignal(int signal) {
    static const char message[] = "\npirates64 crashed. Build " PIRATES_BUILD_ID ". Stack:\n";
    ssize_t ignored = write(STDERR_FILENO, message, sizeof(message) - 1);
    (void)ignored;
    void* frames[64];
    int count = backtrace(frames, 64);
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
    ::signal(signal, SIG_DFL);
    raise(signal);
}

int main(int argc, char** argv) {
    static const int s_crashSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
    for (int signal : s_crashSignals) {
        ::signal(signal, CrashSignal);
    }

    const char* folder = getenv("PIRATES_GAME_DIR");
    if (folder != NULL && folder[0] != '\0' && chdir(folder) != 0) {
        fprintf(stderr, "pirates64: cannot enter PIRATES_GAME_DIR %s\n", folder);
        return 1;
    }
    char current[4096];
    if (getcwd(current, sizeof(current)) == NULL) {
        return 1;
    }
    g_gameFolder = current;

    // DXVK is told which of its window systems to use; the HWND it gets is the SDL window.
    setenv("DXVK_WSI_DRIVER", "SDL3", 0);
    // DXVK draws into the window with Vulkan and the game reads controllers with SDL: one SDL for all three.
    SDL_SetAppMetadata("Sid Meier's Pirates!", PIRATES_BUILD_ID, "pirates64");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "pirates64: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    static std::string s_exePath;
    s_exePath = WindowsPath(g_gameFolder) + "\\pirates64.exe";
    static char* s_argv[2] = {NULL, NULL};
    s_argv[0] = (char*)s_exePath.c_str();
    __argv = s_argv;
    __argc = 1;
    SetCommandLine(argc, argv);
    std::string arguments;
    for (int i = 1; i < argc; ++i) {
        arguments += i > 1 ? " " : "";
        arguments += argv[i];
    }
    int result = WinMain((HINSTANCE)GetModuleHandleA(NULL), NULL, (LPSTR)arguments.c_str(), SW_SHOWNORMAL);
    DestroyHiddenWindow();
    SDL_Quit();
    return result;
}
