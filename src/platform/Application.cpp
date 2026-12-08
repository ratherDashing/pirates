#include "platform/Application.h"

#include <objbase.h>
#include <shlobj.h>
#include <stdlib.h>

#include "core/FileStream.h"
#include "game/GameGlobals.h"
#include "platform/SingleInstance.h"

#ifdef PIRATES_MODERN
#include <shellscalingapi.h>
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif
#endif

#ifndef WM_WTSSESSION_CHANGE
#define WM_WTSSESSION_CHANGE 0x02B1
#endif
#ifndef NOTIFY_FOR_THIS_SESSION
#define NOTIFY_FOR_THIS_SESSION 0
#endif
#ifndef WTS_SESSION_LOGON
#define WTS_SESSION_LOGON 0x5
#define WTS_SESSION_LOGOFF 0x6
#endif

static const char s_windowClassName[] = "WinClass_FXS";

#ifdef PIRATES_MODERN
eWindowMode g_windowMode = WMODE_Borderless;
eWindowMode g_windowModeSetting = WMODE_Borderless;
bool g_bClipCursor = true;
bool g_bHeadlessTest;
int g_monitor;
int g_monitorSetting;

static bool s_bAppForeground;  // a window of the application has the foreground (WM_ACTIVATEAPP)
static bool s_bCursorClipped;  // ClipCursorToWindow confined the cursor
#endif

typedef BOOL(WINAPI* WtsRegisterSessionNotificationFn)(HWND hWnd, DWORD flags);

// ---- The application

GameApp::~GameApp() {
    Quit(0);
}

HWND GameApp::Create(const char* instanceName, const char* title, HINSTANCE hInstance, int clientWidth,
                     int clientHeight, bool fullscreen, HICON icon, HICON smallIcon) {
    if (instanceName != NULL && *instanceName != '\0' &&
        !CheckSingleInstance(instanceName, s_windowClassName, title, &m_instanceMutex.handle)) {
        return m_hWnd;
    }
    if (g_pApp == NULL) {
        g_pApp = this;
        if (CreateGameWindow(this, hInstance, title, clientWidth, clientHeight, icon, smallIcon, fullscreen)) {
            m_hWtsApi = LoadLibraryA("Wtsapi32.dll");
            if (m_hWtsApi != NULL) {
                WtsRegisterSessionNotificationFn registerNotification =
                    (WtsRegisterSessionNotificationFn)GetProcAddress(m_hWtsApi, "WTSRegisterSessionNotification");
                if (registerNotification != NULL) {
                    registerNotification(m_hWnd, NOTIFY_FOR_THIS_SESSION);
                }
            }
            srand(GetTickCount());
            OnCreate();
            GetModuleVersion(m_hInstance, &m_version);
            return m_hWnd;
        }
        g_pApp = NULL;
    }
    return m_hWnd;
}

int GameApp::Run() {
    MSG msg;
    msg.message = WM_USER;
    do {
#ifdef PIRATES_LINUX
        if (SdlPollMessage(&msg)) {
            if (msg.message == WM_QUIT) {
                break;
            }
            WndProc(msg.hwnd, msg.message, msg.wParam, msg.lParam);
        } else if (!m_bQuitting) {
            if (m_bLoggedOff) {
                SdlWaitMessage();
#else
        if (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        } else if (!m_bQuitting) {
            if (m_bLoggedOff) {
                WaitMessage();
#endif
            } else if (!Idle()) {
                Quit(0);
            }
        }
#ifdef PIRATES_MODERN
        // Quitting, and the queue is empty without the WM_QUIT that Quit posted: another message pump on this thread
        // took it and dropped it. SDL's event poll (platform/Gamepad.cpp) does, with a controller open; the loop
        // spun on with no window, the process never ending. The window is gone, so nothing is left to pump.
        else {
            return m_exitCode;
        }
#endif
    } while (msg.message != WM_QUIT);
    return (int)msg.wParam;
}

void GameApp::Quit(int exitCode) {
    if (!m_bQuitting) {
        m_bQuitting = true;
#ifdef PIRATES_MODERN
        m_exitCode = exitCode;
#endif
#ifdef PIRATES_LINUX
        // What DestroyWindow does on Windows: the window's last message, then the window.
        if (m_hWnd != NULL && g_pApp != NULL) {
            WndProc(m_hWnd, WM_DESTROY, 0, 0);
        }
        SdlDestroyWindow();
        SdlPostQuit(exitCode);
#else
        DestroyWindow(m_hWnd);
        PostQuitMessage(exitCode);
#endif
    }
    g_pApp = NULL;
}

const char* GameApp::GetWebBrowser() {
    if (m_webBrowser.Length() == 0) {
        HKEY key;
        if (RegOpenKeyExA(HKEY_CLASSES_ROOT, "http\\shell\\open\\command", 0, KEY_READ, &key) == ERROR_SUCCESS) {
            DWORD size = 0;
            if (RegQueryValueExA(key, NULL, NULL, NULL, NULL, &size) == ERROR_SUCCESS && size > 0) {
                RegQueryValueExA(key, NULL, NULL, NULL, (BYTE*)m_webBrowser.GetBuffer(size), &size);
                m_webBrowser.ReleaseBuffer(size);
            }
            RegCloseKey(key);
        }
        if (m_webBrowser.Length() != 0) {
            if (m_webBrowser.m_chars[0] == '"') {
                int end = m_webBrowser.Find('"', 1);
                if (end >= 0) {
                    m_webBrowser = m_webBrowser.Mid(1, end - 1);
                }
            } else {
                int end = m_webBrowser.Find(' ');
                if (end >= 0) {
                    m_webBrowser = m_webBrowser.Left(end);
                }
            }
        }
    }
    return m_webBrowser.m_chars;
}

void GameApp::GetWindowSize(SIZE* windowSize, int clientWidth, int clientHeight) {
    RECT rect;
    rect.left = 0;
    rect.top = 0;
    rect.right = clientWidth;
    rect.bottom = clientHeight;
#ifndef PIRATES_LINUX
    // (On Linux a window is its client area: the frame around it is the window manager's.)
    AdjustWindowRectEx(&rect, m_windowStyle, FALSE, m_windowExStyle);
#endif
    windowSize->cx = rect.right - rect.left;
    windowSize->cy = rect.bottom - rect.top;
}

bool CreateShortcut(const char* name, const char* target) {
    bool created = false;
    if (name != NULL && *name != '\0' && target != NULL && *target != '\0') {
        bool uninitialize = false;
        IShellLinkA* link;
        HRESULT result = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkA, (void**)&link);
        if (FAILED(result) && CoInitialize(NULL) == S_OK) {
            result = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkA, (void**)&link);
            uninitialize = true;
        }
        if (SUCCEEDED(result)) {
            String description;
            link->SetPath(target);
            description = "Shortcut to ";
            description += name;
            link->SetDescription(description.m_chars);
            IPersistFile* file;
            if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, (void**)&file))) {
                String path;
                if (GetCurrentDirectoryA(MAX_PATH, path.GetBuffer(MAX_PATH)) != 0) {
                    path.ReleaseBuffer();
                    path += "\\";
                    path += name;
                    path += ".lnk";
                    if (!DoesPathExist(path.m_chars)) {
                        WideString widePath;
                        widePath.AssignNarrow(path.m_chars);
                        if (SUCCEEDED(file->Save(widePath.m_chars, TRUE))) {
                            created = true;
                        }
                    }
                }
                file->Release();
            }
            link->Release();
        }
        if (uninitialize) {
            CoUninitialize();
        }
    }
    return created;
}

bool RegisterSaveFileAssociation(const char* extension) {
    bool registered = false;
    if (extension != NULL && *extension != '\0') {
        String dotted;
        String type;
        dotted = extension;
        if (dotted.m_chars[0] != '.') {
            dotted.Insert(0, '.');
        }
        type = extension;
        type.TrimStart('.');
        HKEY key;
        if (RegCreateKeyExA(HKEY_CLASSES_ROOT, dotted.m_chars, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) ==
            ERROR_SUCCESS) {
            if (RegSetValueExA(key, NULL, 0, REG_SZ, (const BYTE*)type.m_chars, type.Length()) == ERROR_SUCCESS) {
                registered = true;
            }
            RegCloseKey(key);
            if (registered) {
                registered = false;
                if (RegCreateKeyExA(HKEY_CLASSES_ROOT, type.m_chars, 0, NULL, 0, KEY_SET_VALUE | KEY_CREATE_SUB_KEY,
                                    NULL, &key, NULL) == ERROR_SUCCESS) {
                    String description;
                    description = "Saved Game";
                    HKEY shell;
                    HKEY open;
                    HKEY command;
                    if (RegSetValueExA(key, NULL, 0, REG_SZ, (const BYTE*)description.m_chars, description.Length()) ==
                            ERROR_SUCCESS &&
                        RegCreateKeyExA(key, "shell", 0, NULL, 0, KEY_SET_VALUE | KEY_CREATE_SUB_KEY, NULL, &shell,
                                        NULL) == ERROR_SUCCESS) {
                        if (RegCreateKeyExA(shell, "open", 0, NULL, 0, KEY_SET_VALUE | KEY_CREATE_SUB_KEY, NULL, &open,
                                            NULL) == ERROR_SUCCESS) {
                            if (RegCreateKeyExA(open, "command", 0, NULL, 0, KEY_SET_VALUE, NULL, &command, NULL) ==
                                ERROR_SUCCESS) {
                                String commandLine;
                                GetModuleFileNameA(NULL, commandLine.GetBuffer(MAX_PATH), MAX_PATH);
                                commandLine.ReleaseBuffer();
                                commandLine += " /FXSLOAD=\"%1\"";
                                if (RegSetValueExA(command, NULL, 0, REG_EXPAND_SZ, (const BYTE*)commandLine.m_chars,
                                                   commandLine.Length()) == ERROR_SUCCESS) {
                                    SHChangeNotify(SHCNE_ASSOCCHANGED, 0, NULL, NULL);
                                    registered = true;
                                }
                                RegCloseKey(command);
                            }
                            RegCloseKey(open);
                        }
                        RegCloseKey(shell);
                    }
                    RegCloseKey(key);
                }
            }
        }
    }
    return registered;
}

String GetCommandLineSaveFile() {
    String commandLine;
    commandLine = GetCommandLineA();
    int pos = commandLine.Find("/FXSLOAD=");
    if (pos >= 0) {
        commandLine = commandLine.Between(&pos, '"', '"');
    } else {
        commandLine.Clear();
    }
    return commandLine;
}

void GameApp::OnCreate() {
    String path;
    if (GetModuleFileNameA(m_hInstance, path.GetBuffer(MAX_PATH), MAX_PATH) != 0) {
        path.ReleaseBuffer();
    } else {
        path.Clear();
    }
    int slash = path.ReverseFind('\\');
    if (slash >= 0) {
        SetCurrentDirectoryA(path.Left(slash).m_chars);
    }
}

// ---- The game window

#ifdef PIRATES_LINUX
int GetMonitorList(HMONITOR* monitors, int capacity) {
    return SdlGetMonitors(monitors, capacity);
}

HMONITOR GetGameMonitor() {
    HMONITOR monitors[MONITOR_LIST_CAPACITY];
    int count = GetMonitorList(monitors, MONITOR_LIST_CAPACITY);
    if (g_monitor >= 1 && g_monitor <= count) {
        return monitors[g_monitor - 1];
    }
    return count > 0 ? monitors[0] : SdlMonitorOfWindow();
}

void GetFrameForClient(HWND, DWORD, DWORD, int clientWidth, int clientHeight, SIZE* frame) {
    frame->cx = clientWidth;
    frame->cy = clientHeight;
}

void ClipCursorToWindow(HWND, bool clip) {
    if (g_bHeadlessTest) {
        return;
    }
    if (clip && g_bClipCursor && g_windowMode != WMODE_Windowed) {
        SdlConfineMouse(true);
        s_bCursorClipped = true;
    } else if (s_bCursorClipped) {
        SdlConfineMouse(false);
        s_bCursorClipped = false;
    }
}
#elif defined(PIRATES_MODERN)
static void GetMonitorRect(HMONITOR monitor, RECT* rect) {
    MONITORINFO info;
    info.cbSize = sizeof(info);
    if (GetMonitorInfoA(monitor, &info)) {
        *rect = info.rcMonitor;
    }
}

// The list GetMonitorList fills, while EnumDisplayMonitors runs.
struct MonitorListBuilder {
    HMONITOR* monitors;
    RECT rects[MONITOR_LIST_CAPACITY];
    bool primary[MONITOR_LIST_CAPACITY];
    int capacity;
    int count;
};

static BOOL CALLBACK AddMonitorToList(HMONITOR monitor, HDC, LPRECT, LPARAM context) {
    MonitorListBuilder* list = (MonitorListBuilder*)context;
    if (list->count >= list->capacity || list->count >= MONITOR_LIST_CAPACITY) {
        return FALSE;
    }
    MONITORINFO info;
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoA(monitor, &info)) {
        return TRUE;
    }
    // Insertion sort: the primary first, then by the left edge, then by the top edge.
    const bool primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    int at = list->count;
    while (at > 0) {
        const RECT& other = list->rects[at - 1];
        const bool before = primary ? !list->primary[at - 1]
                                    : !list->primary[at - 1] &&
                                          (info.rcMonitor.left < other.left ||
                                           (info.rcMonitor.left == other.left && info.rcMonitor.top < other.top));
        if (!before) {
            break;
        }
        list->monitors[at] = list->monitors[at - 1];
        list->rects[at] = list->rects[at - 1];
        list->primary[at] = list->primary[at - 1];
        at--;
    }
    list->monitors[at] = monitor;
    list->rects[at] = info.rcMonitor;
    list->primary[at] = primary;
    list->count++;
    return TRUE;
}

int GetMonitorList(HMONITOR* monitors, int capacity) {
    MonitorListBuilder list;
    list.monitors = monitors;
    list.capacity = capacity;
    list.count = 0;
    EnumDisplayMonitors(NULL, NULL, AddMonitorToList, (LPARAM)&list);
    return list.count;
}

HMONITOR GetGameMonitor() {
    HMONITOR monitors[MONITOR_LIST_CAPACITY];
    int count = GetMonitorList(monitors, MONITOR_LIST_CAPACITY);
    if (g_monitor >= 1 && g_monitor <= count) {
        return monitors[g_monitor - 1];
    }
    if (count > 0) {
        return monitors[0];
    }
    POINT origin = {0, 0};
    return MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
}

void GetFrameForClient(HWND hWnd, DWORD style, DWORD exStyle, int clientWidth, int clientHeight, SIZE* frame) {
    RECT rect;
    SetRect(&rect, 0, 0, clientWidth, clientHeight);
    AdjustWindowRectExForDpi(&rect, style, FALSE, exStyle, GetDpiForWindow(hWnd));
    frame->cx = rect.right - rect.left;
    frame->cy = rect.bottom - rect.top;
}

void ClipCursorToWindow(HWND hWnd, bool clip) {
    if (g_bHeadlessTest) {
        return;
    }
    if (clip && g_bClipCursor && g_windowMode != WMODE_Windowed) {
        RECT client;
        GetClientRect(hWnd, &client);
        POINT topLeft = {client.left, client.top};
        POINT bottomRight = {client.right, client.bottom};
        ClientToScreen(hWnd, &topLeft);
        ClientToScreen(hWnd, &bottomRight);
        SetRect(&client, topLeft.x, topLeft.y, bottomRight.x, bottomRight.y);
        ClipCursor(&client);
        s_bCursorClipped = true;
    } else if (s_bCursorClipped) {
        ClipCursor(NULL);
        s_bCursorClipped = false;
    }
}
#endif

#ifdef PIRATES_MODERN

// The game is active while the application has the foreground and its window is not minimised. The original
// follows WM_ACTIVATE alone, which also comes when a window of the game's own (a message box) takes the activation,
// and comes with the window still minimised when it is restored from the taskbar. Activating again re-applies the
// cursor clip, which Windows drops on its own for the secure desktop.
static void SetGameActive(HWND hWnd, bool active) {
    if (active) {
        if (!g_pApp->m_bActive) {
            g_pApp->m_bActive = true;
            g_pApp->OnActivate();
        }
        ClipCursorToWindow(hWnd, true);
    } else {
        ClipCursorToWindow(hWnd, false);
        if (g_pApp->m_bActive) {
            g_pApp->m_bActive = false;
            g_pApp->OnDeactivate();
        }
    }
}
#endif

#ifdef PIRATES_LINUX
// The same three kinds of window as on Windows, made with SDL. m_windowStyle is kept up as the Windows build has
// it, for the code that asks it what kind of window this is.
bool CreateGameWindow(GameApp* app, HINSTANCE hInstance, const char* title, int clientWidth, int clientHeight, HICON,
                      HICON, bool fullscreen) {
    app->m_windowExStyle = WS_EX_APPWINDOW;
    app->m_windowStyle =
        fullscreen ? WS_POPUP | WS_VISIBLE : WS_VISIBLE | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    RECT monitor;
    RECT work;
    if (!SdlGetMonitorRects(GetGameMonitor(), &monitor, &work)) {
        SetRect(&monitor, 0, 0, clientWidth, clientHeight);
        work = monitor;
    }
    RECT frame;
    bool bordered = false;
    if (g_windowMode == WMODE_Borderless) {
        // The whole monitor, whatever the resolution: Present stretches the back buffer to the window.
        frame = monitor;
    } else if (fullscreen) {
        // Exclusive: the device takes the monitor (DXVK switches the window to full screen); it starts there.
        SetRect(&frame, monitor.left, monitor.top, monitor.left + clientWidth, monitor.top + clientHeight);
    } else {
        // A resizable window, centred on the monitor's work area.
        app->m_windowStyle |= WS_THICKFRAME;
        bordered = true;
        int x = work.left + (clientWidth < work.right - work.left ? (work.right - work.left - clientWidth) / 2 : 0);
        int y = work.top + (clientHeight < work.bottom - work.top ? (work.bottom - work.top - clientHeight) / 2 : 0);
        SetRect(&frame, x, y, x + clientWidth, y + clientHeight);
    }
    // A scripted run's window is never shown.
    app->m_hWnd = SdlCreateWindow(title, &frame, bordered, bordered, g_bHeadlessTest);
    if (app->m_hWnd != NULL) {
        app->m_hInstance = hInstance;
        if (bordered) {
            // The game's smallest resolution is the smallest the window can be dragged to.
            SdlSetMinimumSize(MIN_WINDOW_CLIENT_WIDTH, MIN_WINDOW_CLIENT_HEIGHT);
        }
    }
    return app->m_hWnd != NULL;
}
#else
bool CreateGameWindow(GameApp* app, HINSTANCE hInstance, const char* title, int clientWidth, int clientHeight,
                      HICON icon, HICON smallIcon, bool fullscreen) {
    WNDCLASSEXA windowClass;
    memset(&windowClass, 0, sizeof(windowClass));
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_VREDRAW | CS_HREDRAW | CS_DBLCLKS | CS_OWNDC;
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = hInstance;
    windowClass.hIcon = icon;
    windowClass.hCursor = LoadCursorA(NULL, IDC_ARROW);
    windowClass.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    windowClass.lpszClassName = s_windowClassName;
    windowClass.hIconSm = smallIcon;
    if (RegisterClassExA(&windowClass) != 0) {
        app->m_windowExStyle = WS_EX_APPWINDOW;
        app->m_windowStyle = fullscreen ? WS_POPUP | WS_VISIBLE
                                        : WS_VISIBLE | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
        SIZE windowSize;
        app->GetWindowSize(&windowSize, clientWidth, clientHeight);
#ifdef PIRATES_MODERN
        // Everything is on the monitor Config.ini's Monitor picks (GetGameMonitor), in physical pixels (the exe is
        // per-monitor DPI aware: pirates.manifest).
        HMONITOR monitor = GetGameMonitor();
        MONITORINFO monitorInfo;
        monitorInfo.cbSize = sizeof(monitorInfo);
        if (!GetMonitorInfoA(monitor, &monitorInfo)) {
            SetRect(&monitorInfo.rcMonitor, 0, 0, clientWidth, clientHeight);
            monitorInfo.rcWork = monitorInfo.rcMonitor;
        }
        RECT frame;
        if (g_windowMode == WMODE_Borderless) {
            // The whole monitor, whatever the resolution: the back buffer is the resolution, and Present stretches it
            // to the window.
            frame = monitorInfo.rcMonitor;
        } else if (fullscreen) {
            // Exclusive: the device takes the monitor of its adapter (render/Renderer's CreateRenderer); the window
            // starts there too.
            SetRect(&frame, monitorInfo.rcMonitor.left, monitorInfo.rcMonitor.top,
                    monitorInfo.rcMonitor.left + clientWidth, monitorInfo.rcMonitor.top + clientHeight);
        } else {
            // A window with a sizing border (platform/WinMain's resize handling makes the back buffer follow the client
            // area), whose client area is the resolution in pixels at the monitor's DPI, centred on the monitor's work
            // area; one larger than the work area starts at its top left, so that the caption shows.
            app->m_windowStyle |= WS_THICKFRAME;
            UINT dpiX = USER_DEFAULT_SCREEN_DPI;
            UINT dpiY = USER_DEFAULT_SCREEN_DPI;
            GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
            SetRect(&frame, 0, 0, clientWidth, clientHeight);
            AdjustWindowRectExForDpi(&frame, app->m_windowStyle, FALSE, app->m_windowExStyle, dpiX);
            const RECT& work = monitorInfo.rcWork;
            int width = frame.right - frame.left;
            int height = frame.bottom - frame.top;
            int x = work.left + (width < work.right - work.left ? (work.right - work.left - width) / 2 : 0);
            int y = work.top + (height < work.bottom - work.top ? (work.bottom - work.top - height) / 2 : 0);
            SetRect(&frame, x, y, x + width, y + height);
        }
        if (g_bHeadlessTest) {
            // Never shown, so never activated; no taskbar button.
            app->m_windowExStyle = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
            app->m_windowStyle &= ~WS_VISIBLE;
        }
        app->m_hWnd = CreateWindowExA(app->m_windowExStyle, s_windowClassName, title, app->m_windowStyle, frame.left,
                                      frame.top, frame.right - frame.left, frame.bottom - frame.top, NULL, NULL,
                                      hInstance, NULL);
#else
        app->m_hWnd = CreateWindowExA(app->m_windowExStyle, s_windowClassName, title, app->m_windowStyle,
                                      windowSize.cx / 8, windowSize.cy / 8, windowSize.cx, windowSize.cy, NULL, NULL,
                                      hInstance, NULL);
#endif
        if (app->m_hWnd != NULL) {
            app->m_hInstance = hInstance;
        }
    }
    return app->m_hWnd != NULL;
}
#endif

typedef BOOL(WINAPI* WtsUnRegisterSessionNotificationFn)(HWND hWnd);

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    LRESULT result;
    if (g_pApp->HandleMessage(&result, hWnd, msg, wParam, lParam)) {
        return result;
    }
    switch (msg) {
    case WM_CREATE:
        return 0;
    case WM_DESTROY:
#ifdef PIRATES_MODERN
        ClipCursorToWindow(hWnd, false);
#endif
        g_pApp->OnDestroy();
        if (g_pApp->m_hWtsApi != NULL) {
            WtsUnRegisterSessionNotificationFn unregister = (WtsUnRegisterSessionNotificationFn)GetProcAddress(
                g_pApp->m_hWtsApi, "WTSUnRegisterSessionNotification");
            if (unregister != NULL) {
                unregister(g_pApp->m_hWnd);
            }
            FreeLibrary(g_pApp->m_hWtsApi);
            g_pApp->m_hWtsApi = NULL;
        }
        return 0;
#ifdef PIRATES_MODERN
    case WM_ACTIVATEAPP:
        s_bAppForeground = wParam != FALSE;
#ifdef PIRATES_LINUX
        SetGameActive(hWnd, s_bAppForeground && !SdlIsMinimized());
#else
        SetGameActive(hWnd, s_bAppForeground && !IsIconic(hWnd));
#endif
        return 0;
    case WM_ACTIVATE:
        SetGameActive(hWnd, s_bAppForeground && HIWORD(wParam) == 0);
        return 0;
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) {
            SetGameActive(hWnd, false);
        } else if (s_bAppForeground) {
            SetGameActive(hWnd, true);
        }
        break;
    case WM_DISPLAYCHANGE:
        // The desktop's resolution changed: a borderless window covers its monitor again.
        if (g_windowMode == WMODE_Borderless) {
            RECT frame;
#ifdef PIRATES_LINUX
            if (SdlGetMonitorRects(SdlMonitorOfWindow(), &frame, NULL)) {
                SdlPlaceWindow(frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top, true, true);
            }
#else
            GetWindowRect(hWnd, &frame);
            GetMonitorRect(MonitorFromWindow(hWnd, MONITOR_DEFAULTTOPRIMARY), &frame);
            SetWindowPos(hWnd, NULL, frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
#endif
        }
        break;
#ifndef PIRATES_LINUX
    // (Sizes are pixels throughout on Linux, and the smallest size is the window's own property there:
    // CreateGameWindow.)
    case WM_DPICHANGED:
        // A window moved to a monitor of another scale (or the scale changed) keeps its client area's size in pixels,
        // which is the back buffer's: only the frame takes the new DPI, at the position Windows suggests. A borderless
        // or full-screen window keeps covering its monitor.
        if (g_windowMode == WMODE_Windowed && !IsZoomed(hWnd)) {
            const RECT* suggested = (const RECT*)lParam;
            RECT client;
            GetClientRect(hWnd, &client);
            RECT frame = client;
            AdjustWindowRectExForDpi(&frame, (DWORD)GetWindowLongA(hWnd, GWL_STYLE), FALSE,
                                     (DWORD)GetWindowLongA(hWnd, GWL_EXSTYLE), HIWORD(wParam));
            SetWindowPos(hWnd, NULL, suggested->left, suggested->top, frame.right - frame.left,
                         frame.bottom - frame.top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    case WM_GETMINMAXINFO:
        // The game's smallest resolution is the smallest client area a window can be dragged to.
        if (g_windowMode == WMODE_Windowed) {
            SIZE frame;
            GetFrameForClient(hWnd, (DWORD)GetWindowLongA(hWnd, GWL_STYLE), (DWORD)GetWindowLongA(hWnd, GWL_EXSTYLE),
                              MIN_WINDOW_CLIENT_WIDTH, MIN_WINDOW_CLIENT_HEIGHT, &frame);
            ((MINMAXINFO*)lParam)->ptMinTrackSize.x = frame.cx;
            ((MINMAXINFO*)lParam)->ptMinTrackSize.y = frame.cy;
            return 0;
        }
        break;
#endif
#else
    case WM_ACTIVATE:
        if (LOWORD(wParam) != WA_INACTIVE && HIWORD(wParam) == 0) {
            if (!g_pApp->m_bActive) {
                g_pApp->m_bActive = true;
                g_pApp->OnActivate();
            }
        } else if (g_pApp->m_bActive) {
            g_pApp->m_bActive = false;
            g_pApp->OnDeactivate();
        }
        return 0;
#endif
    case WM_CLOSE:
        g_pApp->Quit(0);
        break;
    case WM_WTSSESSION_CHANGE:
        if (wParam == WTS_SESSION_LOGON) {
            if (g_pApp->m_bLoggedOff) {
                g_pApp->m_bLoggedOff = false;
                g_pApp->OnSessionLogon();
            }
            return 0;
        }
        if (wParam == WTS_SESSION_LOGOFF) {
            if (!g_pApp->m_bLoggedOff) {
                g_pApp->m_bLoggedOff = true;
                g_pApp->OnSessionLogoff();
            }
            return 0;
        }
        break;
    }
#ifdef PIRATES_LINUX
    return 0;
#else
    return DefWindowProcA(hWnd, msg, wParam, lParam);
#endif
}
