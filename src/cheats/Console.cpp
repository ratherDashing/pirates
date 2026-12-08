#include "cheats/Console.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif

#ifdef PIRATES_MODERN
#include <stdio.h>
#include <string.h>

#include "cheats/CheatCommands.h"
#include "game/Challenge.h"
#include "game/GameGlobals.h"
#include "input/Input.h"
#include "platform/HeadlessScript.h"
#include "platform/WinMain.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/SceneModel.h"
#include "render/Widescreen.h"

enum {
    CONSOLE_INPUT_CAPACITY = 128,
    CONSOLE_LINE_CAPACITY = 160,
    CONSOLE_SCROLLBACK = 256,      // output lines kept, oldest dropped first
    CONSOLE_HISTORY = 32,          // input lines kept for Up / Down
    CONSOLE_VISIBLE_LINES = 8,     // output lines shown above the input line
    CONSOLE_TEXT_SIZE = 70,        // DrawHudText's percent
    CONSOLE_MARGIN = 6,            // HUD units around the text
    CONSOLE_FRAME_MS = 15,         // the console's frames are paced to about 60 a second
    // The console's quads and texts go over the held frame's HUD: the interface sorts by depth, and the frame's own
    // HUD counts up from 0 (NextHudModelDepth).
    CONSOLE_DEPTH_FIRST = 2000,
    CONSOLE_KEY_SCAN_CODE = 0x29,  // the key left of 1, whatever the layout calls it
};
static const unsigned int s_consoleBandColour = 0xc0000000;
static const unsigned int s_consoleTextColour = 0xffe0e0e0;
static const unsigned int s_consoleInputColour = 0xffffcc00;

static bool s_bConsoleOpen;        // taking the keyboard
static bool s_bConsoleRequested;   // the key was pressed; RunConsoleIfRequested opens it
static bool s_bConsoleRunning;     // RunConsoleIfRequested's loop is on the stack
static bool s_bConsoleExecuting;   // a command is running: the game's own input reads get the keys
static bool s_bConsoleSubmit;      // Enter was pressed; the loop runs the line outside the message dispatch
static bool s_bConsoleComplete;    // Tab, likewise
static bool s_bConsoleSwallowChar; // the character message of the console's own key is not typed
static char s_consoleInput[CONSOLE_INPUT_CAPACITY];
static char s_consoleLines[CONSOLE_SCROLLBACK][CONSOLE_LINE_CAPACITY];
static int s_consoleLineCount;     // every line printed; the newest is (count - 1) % CONSOLE_SCROLLBACK
static int s_consoleScroll;        // lines scrolled back from the newest
static char s_consoleHistory[CONSOLE_HISTORY][CONSOLE_INPUT_CAPACITY];
static int s_consoleHistoryCount;
static int s_consoleHistoryBrowse; // lines back from the newest while browsing; 0 not browsing

class ConsoleOutput : public CheatOutput {
public:
    virtual void Line(const char* text) {
        char* line = s_consoleLines[s_consoleLineCount % CONSOLE_SCROLLBACK];
        strncpy(line, text, CONSOLE_LINE_CAPACITY - 1);
        line[CONSOLE_LINE_CAPACITY - 1] = '\0';
        s_consoleLineCount++;
        s_consoleScroll = 0;
    }
};

static bool IsConsoleKey(WPARAM wParam, LPARAM lParam) {
    return wParam == VK_OEM_3 || ((lParam >> 16) & 0xff) == CONSOLE_KEY_SCAN_CODE;
}

static void ShowHistoryLine() {
    if (s_consoleHistoryBrowse == 0) {
        s_consoleInput[0] = '\0';
        return;
    }
    strcpy(s_consoleInput, s_consoleHistory[(s_consoleHistoryCount - s_consoleHistoryBrowse) % CONSOLE_HISTORY]);
}

// A typed character; Enter, Tab, Escape and Backspace are taken as keys (their WM_KEYDOWN), not as characters.
static void TypeChar(int c) {
    size_t length = strlen(s_consoleInput);
    if (c >= ' ' && c < 0x7f && length + 1 < CONSOLE_INPUT_CAPACITY) {
        s_consoleInput[length] = (char)c;
        s_consoleInput[length + 1] = '\0';
    }
}

bool ConsoleFilterMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (s_bConsoleExecuting) {
        return false;
    }
    // A key that made no character (a posted one) leaves nothing to swallow by the next key.
    if (msg == WM_KEYDOWN) {
        s_bConsoleSwallowChar = false;
    }
    if (msg == WM_KEYDOWN && IsConsoleKey(wParam, lParam)) {
        if (s_bConsoleOpen) {
            s_bConsoleOpen = false;
        } else if (!g_bCheatsEnabled || s_bConsoleRunning || !g_bIronManSailing) {
            // Only in a career (its sailing loop running, towns and fights included): the main menu and its practice
            // scenes have no game to cheat in, and the console was half drawn over the menu.
            return false;
        } else if (g_bIronManCareer) {
            PlayMenuSound(MNS_Error);
        } else {
            s_bConsoleRequested = true;
        }
        s_bConsoleSwallowChar = true;
        return true;
    }
    if (s_bConsoleSwallowChar && (msg == WM_CHAR || msg == WM_DEADCHAR)) {
        s_bConsoleSwallowChar = false;
        return true;
    }
    if (!s_bConsoleOpen) {
        return false;
    }
    switch (msg) {
    case WM_KEYDOWN:
        switch (wParam) {
        case VK_RETURN:
            s_bConsoleSubmit = true;
            break;
        case VK_TAB:
            s_bConsoleComplete = true;
            break;
        case VK_ESCAPE:
            // Its character follows; the game is not to get it once the console has closed.
            s_bConsoleOpen = false;
            s_bConsoleSwallowChar = true;
            break;
        case VK_BACK: {
            size_t length = strlen(s_consoleInput);
            if (length != 0) {
                s_consoleInput[length - 1] = '\0';
            }
            break;
        }
        case VK_UP:
            if (s_consoleHistoryBrowse < s_consoleHistoryCount && s_consoleHistoryBrowse < CONSOLE_HISTORY) {
                s_consoleHistoryBrowse++;
                ShowHistoryLine();
            }
            break;
        case VK_DOWN:
            if (s_consoleHistoryBrowse > 0) {
                s_consoleHistoryBrowse--;
                ShowHistoryLine();
            }
            break;
        case VK_PRIOR: {
            int kept = s_consoleLineCount < CONSOLE_SCROLLBACK ? s_consoleLineCount : CONSOLE_SCROLLBACK;
            s_consoleScroll += CONSOLE_VISIBLE_LINES - 1;
            if (s_consoleScroll > kept - CONSOLE_VISIBLE_LINES) {
                s_consoleScroll = kept > CONSOLE_VISIBLE_LINES ? kept - CONSOLE_VISIBLE_LINES : 0;
            }
            break;
        }
        case VK_NEXT:
            s_consoleScroll -= CONSOLE_VISIBLE_LINES - 1;
            if (s_consoleScroll < 0) {
                s_consoleScroll = 0;
            }
            break;
        }
        return true;
    case WM_CHAR:
        TypeChar((int)wParam);
        return true;
    case WM_KEYUP:
    case WM_DEADCHAR:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
    case WM_SYSCHAR:
        return true;
    }
    return false;
}

static void DrawConsole() {
    int savedShiftX = g_hudDrawShiftX;
    int savedShiftY = g_hudDrawShiftY;
    g_hudDrawShiftX = 0;
    g_hudDrawShiftY = 0;
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
    // The interface camera sees the HUD in perspective (InitEngine): the console, drawn in front of everything else
    // (CONSOLE_DEPTH_FIRST), is nearer to it than the HUD's plane, and would come out magnified about the screen's
    // centre, its text running off the left edge. It is laid out that much nearer the centre, and smaller, so that
    // it lands where the layout puts it.
    float depth = (g_bHudDepthReversed ? -1.0f : 1.0f) * CONSOLE_DEPTH_FIRST / 100.0f;
    float toPlane = (g_interfaceCameraDistance - depth) / g_interfaceCameraDistance;
    int centreX = g_interfaceWidth / 2;
    int centreY = g_interfaceHeight / 2;
    int textSize = (int)(CONSOLE_TEXT_SIZE * toPlane);
    g_hudTextSize = CONSOLE_TEXT_SIZE;
    int lineHeight = (int)GetHudTextHeight(NULL, "Ay");
    g_hudTextSize = 100;
    int bandHeight = (CONSOLE_VISIBLE_LINES + 1) * lineHeight + CONSOLE_MARGIN * 2;
    g_hudModelCount = CONSOLE_DEPTH_FIRST;
    DrawHudQuad(NULL, 0, 0, 1, 1, centreX + (int)((screenX - centreX) * toPlane),
                centreY + (int)((screenY - centreY) * toPlane), (int)(screenWidth * toPlane) + 1,
                (int)(bandHeight * toPlane) + 1, s_consoleBandColour, 0);
    int x = centreX + (int)((screenX + CONSOLE_MARGIN - centreX) * toPlane);
    float lineY = (float)(screenY + CONSOLE_MARGIN);
    int newest = s_consoleLineCount - 1 - s_consoleScroll;
    for (int row = 0; row < CONSOLE_VISIBLE_LINES; row++) {
        int index = newest - (CONSOLE_VISIBLE_LINES - 1 - row);
        if (index >= 0 && index > s_consoleLineCount - 1 - CONSOLE_SCROLLBACK) {
            DrawHudText(NULL, s_consoleLines[index % CONSOLE_SCROLLBACK], x,
                        centreY + (int)((lineY - centreY) * toPlane), textSize, s_consoleTextColour, HUD_ALIGN_LEFT,
                        -1, 0);
        }
        lineY += lineHeight;
    }
    char input[CONSOLE_INPUT_CAPACITY + 8];
    bool cursorShown = (GetTickCount() / 500) % 2 == 0;
    sprintf(input, "%s> %s%s", s_consoleScroll != 0 ? "^ " : "", s_consoleInput, cursorShown ? "_" : "");
    DrawHudText(NULL, input, x, centreY + (int)((lineY - centreY) * toPlane), textSize, s_consoleInputColour,
                HUD_ALIGN_LEFT, -1, 0);
    g_hudDrawShiftX = savedShiftX;
    g_hudDrawShiftY = savedShiftY;
}

static void SubmitConsoleLine() {
    ConsoleOutput out;
    char line[CONSOLE_INPUT_CAPACITY];
    strcpy(line, s_consoleInput);
    s_consoleInput[0] = '\0';
    s_consoleHistoryBrowse = 0;
    if (line[strspn(line, " ")] == '\0') {
        return;
    }
    if (s_consoleHistoryCount == 0 ||
        strcmp(s_consoleHistory[(s_consoleHistoryCount - 1) % CONSOLE_HISTORY], line) != 0) {
        strcpy(s_consoleHistory[s_consoleHistoryCount % CONSOLE_HISTORY], line);
        s_consoleHistoryCount++;
    }
    char echo[CONSOLE_INPUT_CAPACITY + 4];
    sprintf(echo, "> %s", line);
    out.Line(echo);
    if (_stricmp(line, "clear") == 0) {
        s_consoleLineCount = 0;
        s_consoleScroll = 0;
        return;
    }
    // A command may run the game's own screens (a message box): those read the keys themselves meanwhile.
    s_bConsoleExecuting = true;
    RunCheatCommand(line, out);
    s_bConsoleExecuting = false;
}

bool RunConsoleIfRequested(const char* inputType) {
    if (s_bConsoleRunning || s_bConsoleExecuting) {
        return false;
    }
    g_cheatInputType = inputType;
    bool ran = RunHeadlessCommands();
    if (!s_bConsoleRequested) {
        return ran;
    }
    s_bConsoleRequested = false;
    s_bConsoleOpen = true;
    s_bConsoleRunning = true;
    s_bConsoleSubmit = false;
    s_bConsoleComplete = false;
    int savedHudModelCount = g_hudModelCount;
    int savedHudTextSize = g_hudTextSize;
    BeginOverlayFrames();
    while (s_bConsoleOpen && !g_bQuitting) {
        DWORD frameStart = GetTickCount();
        MSG msg;
#ifdef PIRATES_LINUX
        while (SdlPollMessage(&msg)) {
#else
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
#endif
            if (msg.message == WM_QUIT) {
#ifdef PIRATES_LINUX
                SdlPostQuit((int)msg.wParam);
#else
                PostQuitMessage((int)msg.wParam);
#endif
                s_bConsoleOpen = false;
                break;
            }
#ifdef PIRATES_LINUX
            WndProc(msg.hwnd, msg.message, msg.wParam, msg.lParam);
#else
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
#endif
        }
        if (!s_bConsoleOpen || g_bQuitting) {
            break;
        }
        if (s_bConsoleSubmit) {
            s_bConsoleSubmit = false;
            SubmitConsoleLine();
        }
        if (s_bConsoleComplete) {
            s_bConsoleComplete = false;
            ConsoleOutput out;
            CompleteCheatCommand(s_consoleInput, sizeof(s_consoleInput), out);
        }
        RunHeadlessCommands();
        DrawConsole();
        PresentOverlayFrame();
        DWORD spent = GetTickCount() - frameStart;
        if (spent < CONSOLE_FRAME_MS) {
            Sleep(CONSOLE_FRAME_MS - spent);
        }
    }
    EndOverlayFrames();
    g_hudModelCount = savedHudModelCount;
    g_hudTextSize = savedHudTextSize;
    s_bConsoleOpen = false;
    s_bConsoleRunning = false;
    return true;
}
#endif
